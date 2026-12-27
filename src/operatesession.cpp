#include "operatesession.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <utility>

namespace {
constexpr int maxBytes = 512 * 1024;
QByteArray line(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}
}

OperateSession::OperateSession(int idleTimeoutMs) {
    idle.setSingleShot(true);
    idle.setInterval(idleTimeoutMs);
    connect(&idle, &QTimer::timeout, this, &OperateSession::close);
    handshake.setSingleShot(true);
    handshake.setInterval(15000);
    connect(&handshake, &QTimer::timeout, this, &OperateSession::fail);
}

OperateSession::~OperateSession() {
    close();
    // A worker can be destroyed in its completion handler, before the event
    // loop has reaped a process killed by close(). Only wait during teardown.
    const auto children = findChildren<QProcess *>(Qt::FindDirectChildrenOnly);
    for (auto *process : children) {
        if (process->state() != QProcess::NotRunning)
            process->waitForFinished(1000);
    }
}

void OperateSession::close() {
    idle.stop();
    handshake.stop();
    ready = dispatched = active = false;
    incoming.clear();
    prompt.clear();
    answer.clear();
    sessionId.clear();
    turnId.clear();
    identity.clear();
    if (!child)
        return;

    // Disconnect before killing. A late exit must never complete the next turn.
    auto *old = child;
    child = nullptr;
    old->disconnect(this);
    if (old->state() != QProcess::NotRunning) {
        connect(old, &QProcess::finished, old, &QObject::deleteLater);
        old->kill();
    } else {
        old->deleteLater();
    }
}

void OperateSession::submit(const AgentProvider::Invocation &inv, const QString &directory,
                            const QByteArray &key, const QByteArray &schemaBytes,
                            const QString &modelName, const QString &reasoning, bool allowCodexConfig) {
    prewarm(inv, directory, key, schemaBytes, modelName, reasoning, allowCodexConfig);
    idle.stop();
    turnClock.start();
    reused = dispatched;
    active = true;
    dispatched = false;
    answer.clear();
    turnId.clear();
    usage = {};
    prompt = inv.stdinPayload;
    if (ready)
        sendPrompt();
}

bool OperateSession::matches(const AgentProvider::Invocation &inv, const QByteArray &key) const {
    return child && identity == key && child->state() != QProcess::NotRunning
        && child->program() == inv.program && child->processEnvironment() == inv.environment;
}

void OperateSession::prewarm(const AgentProvider::Invocation &inv, const QString &directory,
                            const QByteArray &key, const QByteArray &schemaBytes,
                            const QString &modelName, const QString &reasoning, bool allowCodexConfig) {
    if (matches(inv, key))
        return;
    close();
    idle.start();
    identity = key;
    provider = inv.providerId;
    model = modelName;
    effort = reasoning;
    schema = QJsonDocument::fromJson(schemaBytes).object();
    requestId = 0;
    auto args = inv.arguments;
    if (provider == "claude") {
        args[args.indexOf("--output-format") + 1] = "stream-json";
        args << "--input-format" << "stream-json" << "--verbose";
    } else if (provider == "gemini") {
        args = {"--acp"};
        if (!model.isEmpty())
            args << "--model" << model;
    } else if (provider == "codex") {
        args = AgentProvider::codexServerArguments();
        // Keep exec's isolation from user-provided instructions, hooks and MCP
        // servers. Older app servers reject this flag before receiving a prompt.
        if (!allowCodexConfig && AgentProvider::codexConfigPresent())
            args << "--ignore-user-config";
    }

    child = new QProcess(this);
    child->setWorkingDirectory(directory);
    child->setProcessEnvironment(inv.environment);
    child->setStandardErrorFile(QProcess::nullDevice());
    connect(child, &QProcess::started, this, &OperateSession::start);
    connect(child, &QProcess::readyReadStandardOutput, this, &OperateSession::read);
    connect(child, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart || error == QProcess::WriteError)
            fail();
    });
    connect(child, &QProcess::finished, this, [this, current = child] {
        read();
        if (current == child)
            fail();
    });
    child->start(inv.program, args);
}

void OperateSession::start() {
    if (provider == "claude" || provider == "antigravity") {
        sendPrompt();
        return;
    }
    handshake.start();
    QJsonObject params{{"clientInfo", QJsonObject{{"name", "waypoint"}, {"version", "1"}}}};
    if (provider == "gemini") {
        params["protocolVersion"] = 1;
        params["clientCapabilities"] = QJsonObject{};
    }
    sendRpc("initialize", params);
}

void OperateSession::sendRpc(const QString &method, const QJsonObject &params) {
    QJsonObject request{{"id", ++requestId}, {"method", method}, {"params", params}};
    if (provider == "gemini")
        request["jsonrpc"] = "2.0";
    child->write(line(request));
}

void OperateSession::sendPrompt() {
    handshake.stop();
    ready = true;
    if (!active)
        return;
    dispatched = true;
    const auto payload = std::exchange(prompt, QByteArray{});
    if (provider == "antigravity") {
        ++requestId;
        child->write(payload);
    } else if (provider == "claude") {
        ++requestId;
        child->write(line({{"type", "user"}, {"message", QJsonObject{
            {"role", "user"}, {"content", QString::fromUtf8(payload)}}}}));
    } else {
        const QJsonArray input{QJsonObject{{"type", "text"}, {"text", QString::fromUtf8(payload)}}};
        if (provider == "gemini") {
            sendRpc("session/prompt", {{"sessionId", sessionId}, {"prompt", input}});
        } else {
            QJsonObject params{{"threadId", sessionId}, {"input", input}, {"outputSchema", schema}};
            if (!effort.isEmpty())
                params["effort"] = effort;
            sendRpc("turn/start", params);
        }
    }
}

void OperateSession::read() {
    auto *current = child;
    const auto bytes = current->readAllStandardOutput();
    const auto turn = requestId;
    if (!active && ready)
        return;
    qsizetype start = 0;
    while (start < bytes.size()) {
        const auto newline = bytes.indexOf('\n', start);
        const auto size = (newline < 0 ? bytes.size() : newline) - start;
        if (incoming.size() + size > maxBytes) {
            fail();
            return;
        }
        incoming.append(bytes.constData() + start, size);
        if (newline < 0)
            return;
        const auto event = QJsonDocument::fromJson(incoming).object();
        incoming.clear();
        start = newline + 1;
        if (!event.isEmpty())
            handle(event);
        if (current != child || (!active && ready) || requestId != turn)
            return;
    }
}

void OperateSession::handle(const QJsonObject &event) {
    if (provider == "gemini" || provider == "codex") {
        handleRpc(event);
        return;
    }
    if (provider == "antigravity") {
        if (event.value("event") != "result") {
            emit activity(event);
            return;
        }
    } else if (event.value("type") != "result") {
        return;
    }
    const auto parsed = AgentProvider::parseStdoutReply(provider, line(event));
    usage = parsed.usage;
    finish(parsed.reply, parsed.error);
}

void OperateSession::handleRpc(const QJsonObject &event) {
    const auto method = event.value("method").toString();
    const auto params = event.value("params").toObject();
    if (!method.isEmpty()) {
        if (event.contains("id")) {
            // The browser is the only action executor. Never grant a server request.
            child->write(line({{"jsonrpc", "2.0"}, {"id", event.value("id")},
                               {"error", QJsonObject{{"code", -32601}, {"message", "Unsupported request"}}}}));
        } else if (dispatched && provider == "codex") {
            handleCodex(method, params);
        } else if (dispatched && method == "session/update" && params.value("sessionId") == sessionId) {
            const auto update = params.value("update").toObject();
            const auto content = update.value("content").toObject();
            if (update.value("sessionUpdate") == "agent_message_chunk" && content.value("type") == "text") {
                answer += content.value("text").toString();
                if (answer.size() > maxBytes)
                    fail();
            }
        }
        return;
    }
    if (event.value("id").toInt(-1) != requestId)
        return;
    if (!event.value("result").isObject()) {
        fail();
        return;
    }
    const auto response = event.value("result").toObject();
    if (requestId == 1) {
        if (provider == "codex") {
            child->write(line({{"method", "initialized"}}));
            QJsonObject settings{{"cwd", child->workingDirectory()}, {"ephemeral", true},
                                 {"approvalPolicy", "never"}, {"sandbox", "read-only"},
                                 {"modelProvider", "openai"}};
            if (!model.isEmpty())
                settings["model"] = model;
            sendRpc("thread/start", settings);
        } else {
            sendRpc("session/new", {{"cwd", child->workingDirectory()}, {"mcpServers", QJsonArray{}}});
        }
    } else if (requestId == 2) {
        sessionId = provider == "codex" ? response.value("thread").toObject().value("id").toString()
                                        : response.value("sessionId").toString();
        if (sessionId.isEmpty())
            fail();
        else
            sendPrompt();
    } else if (provider == "codex") {
        turnId = response.value("turn").toObject().value("id").toString();
        if (turnId.isEmpty())
            fail();
    } else if (response.value("stopReason") == "end_turn") {
        const auto counts = response.value("usage").toObject();
        const auto quota = response.value("_meta").toObject().value("quota").toObject();
        QJsonObject stats = quota.value("token_count").toObject();
        if (!counts.isEmpty())
            stats = {{"input_tokens", counts.value("inputTokens")},
                     {"cached_input_tokens", counts.value("cachedReadTokens")},
                     {"output_tokens", counts.value("outputTokens")}};
        const auto parsed = AgentProvider::parseStdoutReply(provider, line({{"response", answer}, {"stats", stats}}));
        usage = parsed.usage;
        finish(parsed.reply, parsed.error);
    } else {
        fail();
    }
}

void OperateSession::handleCodex(const QString &method, const QJsonObject &params) {
    if (turnId.isEmpty() || params.value("threadId") != sessionId)
        return;
    if (method == "turn/completed") {
        const auto turn = params.value("turn").toObject();
        if (turn.value("id") != turnId)
            return;
        if (turn.value("status") != "completed")
            fail();
        else
            finish(AgentProvider::extractJsonObjectFromText(answer));
    } else if (params.value("turnId") == turnId) {
        if (method == "item/completed") {
            const auto item = params.value("item").toObject();
            if (item.value("type") == "agentMessage")
                answer = item.value("text").toString();
        } else if (method == "thread/tokenUsage/updated") {
            const auto last = params.value("tokenUsage").toObject().value("last").toObject();
            if (!last.isEmpty())
                usage = {{"input_tokens", last.value("inputTokens")},
                         {"cached_input_tokens", last.value("cachedInputTokens")},
                         {"output_tokens", last.value("outputTokens")}};
        }
    }
}

void OperateSession::finish(const QJsonObject &reply, const QString &error) {
    active = false;
    if (qEnvironmentVariableIntValue("WAYPOINT_SESSION_TIMING") == 1)
        qInfo("Waypoint Operate provider=%s session=%s elapsed_ms=%lld", qPrintable(provider),
              reused ? "reused" : "new", static_cast<long long>(turnClock.elapsed()));
    const auto kind = reply.value("action").toObject().value("kind").toString();
    if (!error.isEmpty() || reply.value("answer").toString().trimmed().isEmpty()
            || kind.isEmpty() || kind == "done")
        close();
    else
        idle.start();
    emit result(reply, usage, error);
}

void OperateSession::fail() {
    const bool pending = active;
    const bool beforePrompt = !dispatched;
    const auto key = identity;
    close();
    // A failed handshake is safe to retry. Once a prompt was sent, never replay it.
    if (beforePrompt) {
        if (qEnvironmentVariableIntValue("WAYPOINT_SESSION_TIMING") == 1)
            qInfo("Waypoint Operate provider=%s session=fallback", qPrintable(provider));
        emit unsupported(key, pending);
    } else if (pending)
        emit result({}, {}, AgentProvider::failureErrorMessage(provider));
}
