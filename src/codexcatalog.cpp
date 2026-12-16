#include "codexcatalog.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLatin1String>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QtGlobal>
#include <utility>

namespace {
const QRegularExpression modelId(R"(\A[A-Za-z0-9][A-Za-z0-9._:/-]{0,119}\z)");
const QRegularExpression effortId(R"(\A[a-z][a-z0-9_-]{0,23}\z)");
}

QVariantMap normalizeModelOptions(const QVariantMap &options) {
    const auto model = options.value("model").toString();
    const auto effort = options.value("effort").toString();
    QVariantMap normalized;
    if (modelId.match(model).hasMatch())
        normalized["model"] = model;
    if (effortId.match(effort).hasMatch())
        normalized["effort"] = effort;
    return normalized;
}

CodexCatalog::CodexCatalog(QObject *parent) : QObject(parent) {
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, this, [this] { finish(tr("Codex took too long to list models.")); });
    connect(&process, &QProcess::stateChanged, this, &CodexCatalog::changed);
    connect(&process, &QProcess::readyReadStandardOutput, this, &CodexCatalog::readReplies);
    connect(&process, &QProcess::started, this, [this] {
        const QJsonObject client{{"name", "waypoint"}, {"title", "Waypoint"},
            {"version", QCoreApplication::applicationVersion()}};
        send({{"id", 1}, {"method", "initialize"}, {"params", QJsonObject{{"clientInfo", client}}}});
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(tr("Could not start Codex. Check that codex is on PATH."));
    });
    connect(&process, &QProcess::finished, this, [this] {
        if (pendingId != 0)
            finish(tr("Codex could not list available models."));
    });
}

CodexCatalog::~CodexCatalog() {
    if (busy()) {
        process.kill();
        process.waitForFinished(1000);
    }
}

void CodexCatalog::refresh() {
    if (busy())
        return;
    if (!directory.isValid()) {
        finish(tr("Could not create a temporary workspace."));
        return;
    }
    incoming.clear();
    discovered.clear();
    modelIds.clear();
    cursors.clear();
    pendingId = 1;
    status.clear();
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.remove("OPENAI_API_KEY");
    environment.remove("CODEX_API_KEY");
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(directory.path());
    process.setStandardErrorFile(QProcess::nullDevice());
    timeout.start(timeoutMs);
    process.start("codex", {"app-server", "--listen", "stdio://", "-c", "model_provider=\"openai\"",
        "-c", "sandbox_mode=\"read-only\"", "-c", "mcp_servers={}", "--disable", "plugins", "--disable", "shell_tool"});
}

QString CodexCatalog::defaultModelId() const {
    for (const auto &entry : available) {
        const auto row = entry.toMap();
        if (row.value("default").toBool())
            return row.value("id").toString();
    }
    return available.isEmpty() ? QString() : available.constFirst().toMap().value("id").toString();
}

QVariantMap CodexCatalog::modelInfo(const QString &modelId) const {
    if (modelId.isEmpty())
        return {};
    for (const auto &entry : available) {
        const auto row = entry.toMap();
        if (row.value("id").toString() == modelId)
            return row;
    }
    return {};
}

QVariantList CodexCatalog::effortsForModel(const QString &modelId) const {
    const auto target = modelId.isEmpty() ? defaultModelId() : modelId;
    return modelInfo(target).value("efforts").toList();
}

QVariantMap CodexCatalog::resolveSelection(const QVariantMap &saved) const {
    const auto effortLabel = [](const QString &id) -> QString {
        if (id.isEmpty())
            return tr("Default");
        if (id == QLatin1String("minimal"))
            return tr("Minimal");
        if (id == QLatin1String("low"))
            return tr("Low");
        if (id == QLatin1String("medium"))
            return tr("Medium");
        if (id == QLatin1String("high"))
            return tr("High");
        if (id == QLatin1String("xhigh"))
            return tr("Extra high");
        return id;
    };

    const auto rawModel = saved.value("model").toString();
    const auto rawEffort = saved.value("effort").toString();
    const auto normalized = normalizeModelOptions(saved);
    const auto savedModel = normalized.value("model").toString();
    const auto savedEffort = normalized.value("effort").toString();
    const bool rawInvalid = (!rawModel.isEmpty() && savedModel.isEmpty())
        || (!rawEffort.isEmpty() && savedEffort.isEmpty());

    if (available.isEmpty()) {
        const bool isDefault = savedModel.isEmpty() && savedEffort.isEmpty();
        return {
            {"model", savedModel},
            {"effort", savedEffort},
            {"modelLabel", savedModel.isEmpty() ? tr("Codex default") : savedModel},
            {"effortLabel", effortLabel(savedEffort)},
            {"valid", !rawInvalid && isDefault}
        };
    }

    QString resolvedModel;
    QString resolvedModelLabel = tr("Codex default");
    bool modelValid = true;
    if (!savedModel.isEmpty()) {
        const auto info = modelInfo(savedModel);
        if (!info.isEmpty()) {
            resolvedModel = savedModel;
            const auto label = info.value("label").toString();
            resolvedModelLabel = label.isEmpty() ? savedModel : label;
        } else {
            modelValid = false;
        }
    }

    QString resolvedEffort;
    bool effortValid = true;
    if (!savedEffort.isEmpty()) {
        if (!modelValid) {
            effortValid = false;
        } else {
            const auto supported = effortsForModel(resolvedModel);
            bool found = false;
            for (const auto &entry : supported) {
                if (entry.toMap().value("id").toString() == savedEffort) {
                    found = true;
                    break;
                }
            }
            if (found)
                resolvedEffort = savedEffort;
            else
                effortValid = false;
        }
    }

    return {
        {"model", resolvedModel},
        {"effort", resolvedEffort},
        {"modelLabel", resolvedModelLabel},
        {"effortLabel", effortLabel(resolvedEffort)},
        {"valid", !rawInvalid && modelValid && effortValid}
    };
}

void CodexCatalog::setTimeoutMs(int milliseconds) {
    timeoutMs = qBound(50, milliseconds, 120000);
}

void CodexCatalog::send(const QJsonObject &message) {
    process.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}

void CodexCatalog::requestModels(const QString &cursor) {
    QJsonObject parameters{{"limit", 50}, {"includeHidden", false}};
    if (!cursor.isEmpty())
        parameters["cursor"] = cursor;
    send({{"id", ++pendingId}, {"method", "model/list"}, {"params", parameters}});
}

void CodexCatalog::readReplies() {
    incoming += process.readAllStandardOutput();
    if (incoming.size() > 1024 * 1024) {
        finish(tr("The Codex model list was too large."));
        return;
    }
    while (pendingId != 0) {
        const auto newline = incoming.indexOf('\n');
        if (newline < 0)
            break;
        const auto reply = QJsonDocument::fromJson(incoming.left(newline)).object();
        incoming.remove(0, newline + 1);
        if (reply.value("id").toInt() == pendingId)
            receive(reply);
    }
}

void CodexCatalog::receive(const QJsonObject &reply) {
    const auto value = reply.value("result");
    if (!value.isObject()) {
        finish(tr("Codex could not list available models."));
        return;
    }
    if (pendingId == 1) {
        send({{"method", "initialized"}});
        requestModels();
        return;
    }
    const auto result = value.toObject();
    if (!result.value("data").isArray()) {
        finish(tr("Codex returned an unreadable model list."));
        return;
    }
    for (const auto &entry : result.value("data").toArray()) {
        const auto row = entry.toObject();
        const auto model = row.value("model").toString(row.value("id").toString());
        if (row.value("hidden").toBool() || modelIds.contains(model) || !modelId.match(model).hasMatch())
            continue;
        modelIds.insert(model);
        QVariantList efforts;
        for (const auto &value : row.value("supportedReasoningEfforts").toArray()) {
            const auto option = value.toObject();
            const auto id = option.value("reasoningEffort").toString();
            if (effortId.match(id).hasMatch())
                efforts.append(QVariantMap{{"id", id}, {"description", option.value("description").toString().left(300)}});
        }
        auto label = row.value("displayName").toString().trimmed().left(120);
        if (label.isEmpty())
            label = model;
        discovered.append(QVariantMap{{"id", model}, {"label", label},
            {"default", row.value("isDefault").toBool()}, {"efforts", efforts}});
    }
    const auto cursor = result.value("nextCursor").toString();
    if (!cursor.isEmpty()) {
        if (cursors.size() >= 7 || cursors.contains(cursor) || cursor.size() > 1000) {
            finish(tr("The Codex model list could not be completed."));
            return;
        }
        cursors.insert(cursor);
        requestModels(cursor);
        return;
    }
    available = std::move(discovered);
    finish(available.isEmpty() ? tr("Codex reported no selectable models.") : QString());
}

void CodexCatalog::finish(const QString &notice) {
    pendingId = 0;
    timeout.stop();
    status = notice;
    incoming.clear();
    if (busy())
        process.kill();
    emit changed();
}
