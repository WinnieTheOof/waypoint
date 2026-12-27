#include "agentprovider.h"
#include "backend.h"
#include "chathistory.h"
#include "meetings.h"
#include "modelprefs.h"
#include "researchgroup.h"
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUuid>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

namespace {

bool writeExecutable(const QString &path, const QByteArray &content) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (file.write(content) != content.size())
        return false;
    file.close();
    return QFile::setPermissions(path,
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
        | QFileDevice::ReadGroup | QFileDevice::ExeGroup
        | QFileDevice::ReadOther | QFileDevice::ExeOther);
}

QString jsonQuote(const QString &value) {
    const QByteArray compact = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(compact.mid(1, compact.size() - 2));
}

QByteArray fakeCodexScript(const QString &logPath) {
    QString script = QStringLiteral(
        "#!/usr/bin/env python3\n"
        "import json, os, sys\n"
        "LOG_PATH = ") + jsonQuote(logPath) + QStringLiteral("\n"
        "ISOLATED = ['OPENAI_API_KEY','CODEX_API_KEY','OPENAI_ORG_ID','ANTHROPIC_API_KEY','ANTHROPIC_AUTH_TOKEN','CLAUDE_API_KEY','AWS_ACCESS_KEY_ID','AWS_SECRET_ACCESS_KEY','AWS_SESSION_TOKEN','AWS_PROFILE','GEMINI_API_KEY','GOOGLE_API_KEY','GOOGLE_APPLICATION_CREDENTIALS','GOOGLE_CLOUD_PROJECT','CLOUDSDK_AUTH_ACCESS_TOKEN','GITHUB_TOKEN']\n"
        "leaked = [k for k in ISOLATED if k in os.environ]\n"
        "prompt = sys.stdin.read()\n"
        "argv = sys.argv[1:]\n"
        "out_file = argv[argv.index('--output-last-message') + 1]\n"
        "with open(LOG_PATH, 'a', encoding='utf-8') as f:\n"
        "    f.write(json.dumps({'bin': 'codex', 'argv': argv, 'leaked': leaked}) + '\\n')\n"
        "if '\"browser_role\":\"plan\"' in prompt or 'Plan a delegated read-only browser task' in prompt:\n"
        "    reply = {\n"
        "        'answer': 'Codex delegated plan',\n"
        "        'assignments': [\n"
        "            {'name': 'Spec A', 'objective': 'Check specs A', 'url': 'https://a.example/item'},\n"
        "            {'name': 'Spec B', 'objective': 'Check specs B', 'url': 'https://b.example/item'}\n"
        "        ]\n"
        "    }\n"
        "elif 'Operate the user\\'s tab' in prompt:\n"
        "    reply = {'answer': 'Codex click', 'open_url': '', 'find_text': '', 'action': {'kind': 'click', 'target': 2, 'value': ''}}\n"
        "elif 'Run live web searches' in prompt:\n"
        "    reply = {'answer': 'Codex research evidence', 'open_url': '', 'find_text': '', 'action': {'kind': 'done', 'target': 0, 'value': ''}}\n"
        "else:\n"
        "    reply = {\n"
        "        'answer': 'Codex answer',\n"
        "        'open_url': '',\n"
        "        'find_text': '',\n"
        "        'action': {'kind': 'done', 'target': 0, 'value': ''},\n"
        "        'result_table': {'title': 'Compare', 'columns': ['Item', 'Price'], 'rows': [{'cells': ['A', '100'], 'url': 'https://a.example/item'}]}\n"
        "    }\n"
        "with open(out_file, 'w', encoding='utf-8') as f:\n"
        "    json.dump(reply, f)\n"
        "print(json.dumps({'type': 'turn.completed', 'usage': {'input_tokens': 120, 'cached_input_tokens': 20, 'output_tokens': 40}}))\n");
    return script.toUtf8();
}

QByteArray fakeClaudeScript(const QString &logPath) {
    QString script = QStringLiteral(
        "#!/usr/bin/env python3\n"
        "import json, os, sys\n"
        "LOG_PATH = ") + jsonQuote(logPath) + QStringLiteral("\n"
        "ISOLATED = ['OPENAI_API_KEY','CODEX_API_KEY','OPENAI_ORG_ID','ANTHROPIC_API_KEY','ANTHROPIC_AUTH_TOKEN','CLAUDE_API_KEY','AWS_ACCESS_KEY_ID','AWS_SECRET_ACCESS_KEY','AWS_SESSION_TOKEN','AWS_PROFILE','GEMINI_API_KEY','GOOGLE_API_KEY','GOOGLE_APPLICATION_CREDENTIALS','GOOGLE_CLOUD_PROJECT','CLOUDSDK_AUTH_ACCESS_TOKEN','GITHUB_TOKEN']\n"
        "leaked = [k for k in ISOLATED if k in os.environ]\n"
        "prompt = sys.stdin.read()\n"
        "argv = sys.argv[1:]\n"
        "with open(LOG_PATH, 'a', encoding='utf-8') as f:\n"
        "    f.write(json.dumps({'bin': 'claude', 'argv': argv, 'leaked': leaked}) + '\\n')\n"
        "if 'Plan a delegated read-only browser task' in prompt:\n"
        "    payload = {\n"
        "        'answer': 'Claude delegated plan',\n"
        "        'assignments': [\n"
        "            {'name': 'Store A', 'objective': 'Inspect A', 'url': 'https://a.example/deal'},\n"
        "            {'name': 'Store B', 'objective': 'Inspect B', 'url': 'https://b.example/deal'}\n"
        "        ]\n"
        "    }\n"
        "    out = {'type': 'result', 'is_error': False, 'structured_output': payload, 'usage': {'input_tokens': 90, 'cache_read_input_tokens': 10, 'output_tokens': 35}}\n"
        "elif 'Operate the user\\'s tab' in prompt:\n"
        "    payload = {'answer': 'Claude click', 'open_url': '', 'find_text': '', 'action': {'kind': 'click', 'target': 3, 'value': ''}}\n"
        "    out = {'type': 'result', 'is_error': False, 'result': '```json\\n' + json.dumps(payload) + '\\n```', 'usage': {'input_tokens': 80, 'cache_read_input_tokens': 0, 'output_tokens': 25}}\n"
        "elif 'Run live web searches' in prompt:\n"
        "    payload = {'answer': 'Claude research evidence', 'open_url': '', 'find_text': '', 'action': {'kind': 'done', 'target': 0, 'value': ''}}\n"
        "    out = {'type': 'result', 'is_error': False, 'structured_output': payload, 'usage': {'input_tokens': 70, 'cache_read_input_tokens': 5, 'output_tokens': 30}}\n"
        "else:\n"
        "    payload = {\n"
        "        'answer': 'Claude answer',\n"
        "        'open_url': '',\n"
        "        'find_text': '',\n"
        "        'action': {'kind': 'done', 'target': 0, 'value': ''},\n"
        "        'result_table': {'title': 'Compare', 'columns': ['Item', 'Price'], 'rows': [{'cells': ['B', '200'], 'url': 'https://b.example/deal'}]}\n"
        "    }\n"
        "    out = {'type': 'result', 'is_error': False, 'structured_output': payload, 'usage': {'input_tokens': 110, 'cache_read_input_tokens': 15, 'output_tokens': 45}}\n"
        "print(json.dumps(out))\n");
    return script.toUtf8();
}

QByteArray fakeGeminiScript(const QString &logPath) {
    QString script = QStringLiteral(
        "#!/usr/bin/env python3\n"
        "import json, os, sys\n"
        "LOG_PATH = ") + jsonQuote(logPath) + QStringLiteral("\n"
        "ISOLATED = ['OPENAI_API_KEY','CODEX_API_KEY','OPENAI_ORG_ID','ANTHROPIC_API_KEY','ANTHROPIC_AUTH_TOKEN','CLAUDE_API_KEY','AWS_ACCESS_KEY_ID','AWS_SECRET_ACCESS_KEY','AWS_SESSION_TOKEN','AWS_PROFILE','GEMINI_API_KEY','GOOGLE_API_KEY','GOOGLE_APPLICATION_CREDENTIALS','GOOGLE_CLOUD_PROJECT','CLOUDSDK_AUTH_ACCESS_TOKEN','GITHUB_TOKEN']\n"
        "leaked = [k for k in ISOLATED if k in os.environ]\n"
        "prompt = sys.stdin.read()\n"
        "argv = sys.argv[1:]\n"
        "with open(LOG_PATH, 'a', encoding='utf-8') as f:\n"
        "    f.write(json.dumps({'bin': 'gemini', 'argv': argv, 'leaked': leaked}) + '\\n')\n"
        "if 'Plan a delegated read-only browser task' in prompt:\n"
        "    payload = {\n"
        "        'answer': 'Gemini delegated plan',\n"
        "        'assignments': [\n"
        "            {'name': 'Deal 1', 'objective': 'Check deal 1', 'url': 'https://a.example/laptop'},\n"
        "            {'name': 'Deal 2', 'objective': 'Check deal 2', 'url': 'https://b.example/laptop'}\n"
        "        ]\n"
        "    }\n"
        "elif 'Operate the user\\'s tab' in prompt:\n"
        "    payload = {'answer': 'Gemini click', 'open_url': '', 'find_text': '', 'action': {'kind': 'click', 'target': 4, 'value': ''}}\n"
        "elif 'Run live web searches' in prompt:\n"
        "    payload = {'answer': 'Gemini research evidence', 'open_url': '', 'find_text': '', 'action': {'kind': 'done', 'target': 0, 'value': ''}}\n"
        "else:\n"
        "    payload = {\n"
        "        'answer': 'Gemini answer',\n"
        "        'open_url': '',\n"
        "        'find_text': '',\n"
        "        'action': {'kind': 'done', 'target': 0, 'value': ''},\n"
        "        'result_table': {'title': 'Compare', 'columns': ['Item', 'Price'], 'rows': [{'cells': ['C', '300'], 'url': 'https://c.example/laptop'}]}\n"
        "    }\n"
        "out = {\n"
        "    'response': '```json\\n' + json.dumps(payload) + '\\n```',\n"
        "    'stats': {'models': {'gemini-2.5-pro': {'tokens': {'prompt': 140, 'cached': 30, 'candidates': 55}}}}\n"
        "}\n"
        "print(json.dumps(out))\n");
    return script.toUtf8();
}

QByteArray fakeAntigravityScript(const QString &logPath) {
    QString script = QStringLiteral(
        "#!/usr/bin/env python3\n"
        "import json, os, sys\n"
        "LOG_PATH = ") + jsonQuote(logPath) + QStringLiteral("\n"
        "ISOLATED = ['OPENAI_API_KEY','CODEX_API_KEY','OPENAI_ORG_ID','ANTHROPIC_API_KEY','ANTHROPIC_AUTH_TOKEN','CLAUDE_API_KEY','AWS_ACCESS_KEY_ID','AWS_SECRET_ACCESS_KEY','AWS_SESSION_TOKEN','AWS_PROFILE','GEMINI_API_KEY','GOOGLE_API_KEY','GOOGLE_APPLICATION_CREDENTIALS','GOOGLE_CLOUD_PROJECT','CLOUDSDK_AUTH_ACCESS_TOKEN','GITHUB_TOKEN']\n"
        "leaked = [k for k in ISOLATED if k in os.environ]\n"
        "argv = sys.argv[1:]\n"
        "def flag_val(flag):\n"
        "    if flag not in argv:\n"
        "        return None\n"
        "    idx = argv.index(flag)\n"
        "    return argv[idx + 1] if idx + 1 < len(argv) else None\n"
        "if any(f in argv for f in ('-p', '--print', '--prompt', '-')):\n"
        "    sys.stderr.write('unexpected print flag in stream-json mode\\n')\n"
        "    sys.exit(2)\n"
        "if flag_val('--input-format') != 'stream-json' or flag_val('--output-format') != 'stream-json':\n"
        "    sys.stderr.write('expected --input-format stream-json --output-format stream-json\\n')\n"
        "    sys.exit(2)\n"
        "schema_path = flag_val('--json-schema')\n"
        "if not schema_path or not os.path.isfile(schema_path):\n"
        "    sys.stderr.write('missing or unreadable --json-schema file\\n')\n"
        "    sys.exit(2)\n"
        "with open(schema_path, 'r', encoding='utf-8') as sf:\n"
        "    json.load(sf)\n"
        "prompt = ''\n"
        "for raw_line in sys.stdin.read().splitlines():\n"
        "    raw_line = raw_line.strip()\n"
        "    if not raw_line:\n"
        "        continue\n"
        "    ev = json.loads(raw_line)\n"
        "    if ev.get('event') == 'user':\n"
        "        msg = ev.get('message') or {}\n"
        "        content = msg.get('content')\n"
        "        if isinstance(content, str):\n"
        "            prompt = content\n"
        "if not prompt:\n"
        "    sys.stderr.write('missing user event prompt on stdin\\n')\n"
        "    sys.exit(2)\n"
        "with open(LOG_PATH, 'a', encoding='utf-8') as f:\n"
        "    f.write(json.dumps({'bin': 'agy', 'argv': argv, 'leaked': leaked, 'prompt': prompt}) + '\\n')\n"
        "if 'Plan a delegated read-only browser task' in prompt:\n"
        "    payload = {\n"
        "        'answer': 'Antigravity delegated plan',\n"
        "        'assignments': [\n"
        "            {'name': 'Deal 1', 'objective': 'Check deal 1', 'url': 'https://a.example/laptop'},\n"
        "            {'name': 'Deal 2', 'objective': 'Check deal 2', 'url': 'https://b.example/laptop'}\n"
        "        ]\n"
        "    }\n"
        "elif 'Operate the user\\'s tab' in prompt:\n"
        "    payload = {'answer': 'Antigravity click', 'open_url': '', 'find_text': '', 'action': {'kind': 'click', 'target': 5, 'value': ''}}\n"
        "elif 'Run live web searches' in prompt:\n"
        "    payload = {'answer': 'Antigravity research evidence', 'open_url': '', 'find_text': '', 'action': {'kind': 'done', 'target': 0, 'value': ''}}\n"
        "else:\n"
        "    payload = {\n"
        "        'answer': 'Antigravity answer',\n"
        "        'open_url': '',\n"
        "        'find_text': '',\n"
        "        'action': {'kind': 'done', 'target': 0, 'value': ''},\n"
        "        'result_table': {'title': 'Compare', 'columns': ['Item', 'Price'], 'rows': [{'cells': ['D', '400'], 'url': 'https://d.example/laptop'}]}\n"
        "    }\n"
        "print(json.dumps({'event': 'init', 'conversation_id': 'conv-agy-1', 'init': {'cwd': os.getcwd()}}))\n"
        "print(json.dumps({'event': 'step_update', 'step_update': {'conversation_id': 'conv-agy-1', 'step_index': 0, 'state': 'DONE', 'step_type': 'user_input'}}))\n"
        "out = {\n"
        "    'event': 'result',\n"
        "    'result': {\n"
        "        'conversation_id': 'conv-agy-1',\n"
        "        'status': 'SUCCESS',\n"
        "        'response': json.dumps(payload),\n"
        "        'structured_output': payload,\n"
        "        'usage': {'input_tokens': 160, 'output_tokens': 65, 'thinking_tokens': 20, 'cache_read_tokens': 40, 'total_tokens': 225}\n"
        "    }\n"
        "}\n"
        "print(json.dumps(out))\n");
    return script.toUtf8();
}

QList<QJsonObject> readLogLines(const QString &logPath) {
    QList<QJsonObject> out;
    QFile f(logPath);
    if (!f.open(QIODevice::ReadOnly))
        return out;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.trimmed().isEmpty())
            continue;
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (doc.isObject())
            out.append(doc.object());
    }
    return out;
}

} // namespace

class MultiProviderTests : public QObject {
    Q_OBJECT

private slots:
    void resolvesProviderExecutables() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto home = dir.filePath("Test Home");
        const auto bin = home + "/.local/bin";
        QVERIFY(QDir().mkpath(bin));
        const QString name = "waypoint-test-cli";
        const auto tool = bin + "/" + name;
        QVERIFY(writeExecutable(tool, "#!/bin/sh\nexit 0\n"));
        QCOMPARE(AgentProvider::resolveExecutable(tool), tool);
        QVERIFY(AgentProvider::resolveExecutable(bin).isEmpty());
#ifdef Q_OS_MACOS
        const auto oldPath = qgetenv("PATH"), oldHome = qgetenv("HOME");
        const auto restore = qScopeGuard([&] {
            qputenv("PATH", oldPath);
            qputenv("HOME", oldHome);
        });
        qputenv("HOME", home.toUtf8());
        qputenv("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
        QCOMPARE(AgentProvider::resolveExecutable(name), tool);
        QVERIFY(AgentProvider::sanitizedEnvironment().value("PATH").split(':').contains(bin));
        QVERIFY(writeExecutable(dir.filePath(name), "#!/bin/sh\nexit 0\n"));
        qputenv("PATH", dir.path().toUtf8() + ":" + qgetenv("PATH"));
        QCOMPARE(AgentProvider::resolveExecutable(name), dir.filePath(name));
#endif
        QVERIFY(QFile::setPermissions(tool, QFileDevice::ReadOwner));
        QVERIFY(AgentProvider::resolveExecutable(tool).isEmpty());
    }
    void persistentOperate_data() {
        QTest::addColumn<QString>("provider");
        for (const auto &id : AgentProvider::cliProviderIds())
            QTest::newRow(qPrintable(id)) << id;
    }

    void persistentOperate() {
        QFETCH(QString, provider);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile script(QFINDTESTDATA("operate_provider.py"));
        QVERIFY(script.open(QFile::ReadOnly));
        auto fixture = script.readAll();
        fixture.replace("    print(event[8:], flush=True)", R"(    print(event[8:], flush=True)
    if 'thread' in obj.get('result', {}) or 'sessionId' in obj.get('result', {}):
        (binary.parent / 'ready').touch())");
        fixture.replace("    turn += 1", R"(    if state.get('expect_delta'):
        assert state.get('text_unchanged') and 'text' not in state
    elif state['page'] in ('first','after-done'):
        assert len(state['text']) == 10000
    turn += 1)");
        QVERIFY(writeExecutable(dir.filePath(AgentProvider::binaryName(provider)), fixture));
        const auto oldPath = qgetenv("PATH");
        const auto oldHome = qgetenv("HOME");
        const auto restore = qScopeGuard([&] {
            qputenv("PATH", oldPath);
            qputenv("HOME", oldHome);
        });
        qputenv("PATH", dir.path().toUtf8() + ":" + oldPath);
        qputenv("HOME", dir.path().toUtf8());

        Backend backend;
        QSignalSpy done(&backend, &Backend::completed);
        QSignalSpy tokens(&backend, &Backend::tokenUsage);
        QJsonObject request{{"provider", provider}, {"question", "Find the fixture"},
                            {"model", "fixture-1"}, {"effort", "high"}, {"operate_tab", true},
                            {"operate_session", "run-1"}, {"usage_chat", "chat-a"}};
        const auto log = dir.filePath("events");
        backend.prewarmOperateSession(request);
        QTRY_COMPARE_WITH_TIMEOUT(readLogLines(log).size(), 1, 5000);
        if (provider == "codex" || provider == "gemini")
            QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(dir.filePath("ready")), 5000);
        QVERIFY(!backend.busy());
        QCOMPARE(done.count(), 0);
        const auto run = [&](const QString &page, int turn, const QString &action = "click") {
            done.clear();
            tokens.clear();
            request["browser_state"] = QJsonObject{{"page", page}, {"action", action},
                {"text", QString(10000, turn == 3 ? 'b' : 'a')}, {"expect_delta", page == "first" && turn == 2}};
            backend.askWithContext(request);
            QVERIFY(backend.busy());
            QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 5000);
            QVERIFY(!backend.busy());
            QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
            QCOMPARE(backend.answer(), QString("turn %1 on %2").arg(turn).arg(page));
            QCOMPARE(backend.action().value("target").toInt(), turn);
            QCOMPARE(tokens.count(), 1);
            QCOMPARE(tokens.first().at(1).toString(), request.value("usage_chat").toString());
            const auto usage = tokens.first().at(2).toMap();
            QCOMPARE(usage.value("input_tokens").toInt(), turn * 10);
            QCOMPARE(usage.value("provider").toString(), provider);
        };
        run("first", 1);
        run("first", 2);
        run("first", 3, "done");
        const auto first = readLogLines(log);
        QCOMPARE(first.size(), 4); // One launch, three distinct prompts.
        for (const auto &event : first)
            QCOMPARE(event.value("pid"), first.first().value("pid"));
        backend.prewarmOperateSession(request);
        run("after-done", 1); // Attach immediately, before the event loop delivers started().
        QCOMPARE(readLogLines(log).size(), 6);
        request["model"] = "fixture-2";
        run("new-model", 1);
        request["usage_chat"] = "chat-b";
        run("new-chat", 1);
        request["operate_session"] = "run-2";
        run("new-task", 1);
        backend.endOperateSession();
        run("explicit-close", 1);
        request["browser_role"] = "worker";
        request["operate_tab"] = false;
        run("worker", 1);
        run("worker-next", 2);
        QCOMPARE(tokens.first().at(0).toString(), QString("delegated"));

        auto before = readLogLines(log).size();
        for (const auto &failure : {"crash", "oversize", "wait"}) {
            done.clear();
            request["browser_state"] = QJsonObject{{"page", "failure"}, {failure, true}};
            backend.askWithContext(request);
            if (QString(failure) == "wait") {
                // Launch and prompt receipt are separate events during an RPC handshake.
                QTRY_COMPARE_WITH_TIMEOUT(readLogLines(log).size(), before + 2, 5000);
                backend.stop();
            }
            QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 5000);
            QVERIFY(!backend.succeeded());
            QVERIFY(!backend.busy());
            const auto events = readLogLines(log);
            QCOMPARE(events.last().value("kind").toString(), QString("turn"));
            QCOMPARE(events.size() - before, failure == QString("crash") ? 1 : 2);
            before = events.size();
        }
        run("after-cancel", 1, "done");
    }

    void idleOperateProcessExpiresBetweenApprovals() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile script(QFINDTESTDATA("operate_provider.py"));
        QVERIFY(script.open(QFile::ReadOnly));
        const auto tool = dir.filePath("claude");
        QVERIFY(writeExecutable(tool, script.readAll()));
        const auto payload = QJsonDocument(QJsonObject{
            {"browser_state", QJsonObject{{"page", "approval"}}}
        }).toJson(QJsonDocument::Compact);
        auto inv = AgentProvider::prepareInvocation("claude", "Fixture\n" + QString::fromUtf8(payload),
                                                    "{}", {}, {}, false, {}, {});
        inv.program = tool;
        OperateSession session(35);
        QSignalSpy result(&session, &OperateSession::result);
        for (int step = 1; step <= 2; ++step) {
            session.submit(inv, dir.path(), "same-task", "{}", {}, {}, false);
            QTRY_COMPARE_WITH_TIMEOUT(result.size(), step, 5000);
            QVERIFY(!session.busy());
            QCOMPARE(result.last().first().toJsonObject().value("answer").toString(), QString("turn 1 on approval"));
            QTest::qWait(100);
        }
        QCOMPARE(result.size(), 2);
    }

    void legacyCodexFallsBackOnlyBeforeDispatch() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto log = dir.filePath("legacy.jsonl");
        const auto oldPath = qgetenv("PATH");
        const auto oldHome = qgetenv("HOME");
        const auto restore = qScopeGuard([&] {
            qputenv("PATH", oldPath);
            qputenv("HOME", oldHome);
        });
        qputenv("PATH", dir.path().toUtf8() + ":" + oldPath);
        qputenv("HOME", dir.path().toUtf8());
        QVERIFY(QDir().mkpath(dir.filePath(".codex")));
        QFile config(dir.filePath(".codex/config.toml"));
        QVERIFY(config.open(QFile::WriteOnly));
        config.close();
        AgentProviderRegistry registry(dir.path(), false);
        QVERIFY(registry.codexConfigPresent());
        QVERIFY(!registry.allowCodexSessionConfig());
        registry.setAllowCodexSessionConfig(true);
        QVERIFY(AgentProviderRegistry(dir.path(), false).allowCodexSessionConfig());
        AgentProviderRegistry guest(dir.path(), true);
        guest.setAllowCodexSessionConfig(true);
        QVERIFY(!guest.allowCodexSessionConfig());
        auto script = fakeCodexScript(log);
        script.replace("prompt = sys.stdin.read()",
                       "if sys.argv[1] == 'app-server':\n"
                       "    assert '--ignore-user-config' in sys.argv\n"
                       "    event = json.loads(sys.stdin.readline())\n"
                       "    assert event['method'] == 'initialize'\n"
                       "    with open(LOG_PATH, 'a') as log: print(json.dumps({'bin':'unsupported'}), file=log)\n"
                       "    sys.exit(2)\n"
                       "prompt = sys.stdin.read()");
        QVERIFY(writeExecutable(dir.filePath("codex"), script));
        Backend backend;
        QSignalSpy done(&backend, &Backend::completed);
        const QJsonObject legacy{{"question", "Find the filter"}, {"operate_tab", true},
                                 {"operate_session", "legacy"}, {"provider", "codex"}};
        backend.prewarmOperateSession(legacy);
        QTRY_COMPARE_WITH_TIMEOUT(readLogLines(log).size(), 1, 5000);
        QCOMPARE(done.count(), 0);
        for (int step = 1; step <= 2; ++step) {
            backend.askWithContext(legacy);
            QTRY_COMPARE_WITH_TIMEOUT(done.count(), step, 5000);
            QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
            QCOMPARE(backend.answer(), QString("Codex click"));
        }
        const auto events = readLogLines(log);
        QCOMPARE(events.size(), 3);
        QCOMPARE(events.first().value("bin").toString(), QString("unsupported"));
        QCOMPARE(events.last().value("bin").toString(), QString("codex"));

        QFile modern(QFINDTESTDATA("operate_provider.py"));
        QVERIFY(modern.open(QFile::ReadOnly));
        QVERIFY(writeExecutable(dir.filePath("codex"), modern.readAll()));
        QVERIFY(backend.setProperty("allowCodexSessionConfig", registry.allowCodexSessionConfig()));
        for (int step = 1; step <= 2; ++step) {
            backend.askWithContext({{"question", "Find the filter"}, {"operate_tab", true},
                                    {"operate_session", "configured"}, {"provider", "codex"},
                                    {"model", "fixture-1"}, {"effort", "high"},
                                    {"browser_state", QJsonObject{{"page", "configured"},
                                                                  {"action", step == 1 ? "click" : "done"}}}});
            QTRY_COMPARE_WITH_TIMEOUT(done.count(), step + 2, 5000);
            QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
            QCOMPARE(backend.action().value("target").toInt(), step);
        }
        registry.reset();
        QVERIFY(!registry.allowCodexSessionConfig());
        QVERIFY(!AgentProviderRegistry(dir.path(), false).allowCodexSessionConfig());
    }

    void registryOnboardingPersistencePrivateAndReset() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        const QString profileDir = dir.filePath(QStringLiteral("profile"));
        QVERIFY(QDir().mkpath(binDir));
        QVERIFY(QDir().mkpath(profileDir));

        QVERIFY(writeExecutable(binDir + QStringLiteral("/codex"), "#!/bin/sh\nexit 0\n"));
        QVERIFY(writeExecutable(binDir + QStringLiteral("/claude"), "#!/bin/sh\nexit 0\n"));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8());
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        QCOMPARE(AgentProvider::normalizeProviderId(QString()), QStringLiteral("codex"));
        QCOMPARE(AgentProvider::normalizeProviderId(QStringLiteral("OpenAI")), QStringLiteral("codex"));
        QCOMPARE(AgentProvider::normalizeProviderId(QStringLiteral("Claude")), QStringLiteral("claude"));
        QCOMPARE(AgentProvider::normalizeProviderId(QStringLiteral("Google")), QStringLiteral("gemini"));
        QCOMPARE(AgentProvider::normalizeProviderId(QStringLiteral("agy")), QStringLiteral("antigravity"));
        QCOMPARE(AgentProvider::normalizeProviderId(QStringLiteral("Antigravity")), QStringLiteral("antigravity"));
        QVERIFY(AgentProvider::normalizeProviderId(QStringLiteral("unknown-ai")).isEmpty());

        AgentProviderRegistry registry(profileDir, false);
        QCOMPARE(registry.activeProvider(), QStringLiteral("codex"));
        QVERIFY(!registry.configured());
        QVERIFY(registry.needsOnboarding());

        QVERIFY(registry.providerDetails(QStringLiteral("codex")).value(QStringLiteral("installed")).toBool());
        QVERIFY(registry.providerDetails(QStringLiteral("claude")).value(QStringLiteral("installed")).toBool());
        QVERIFY(!registry.providerDetails(QStringLiteral("gemini")).value(QStringLiteral("installed")).toBool());
        QVERIFY(!registry.providerDetails(QStringLiteral("antigravity")).value(QStringLiteral("installed")).toBool());
        QVERIFY(registry.providerDetails(QStringLiteral("codex")).value(QStringLiteral("supportsEffort")).toBool());
        QVERIFY(registry.providerDetails(QStringLiteral("claude")).value(QStringLiteral("supportsEffort")).toBool());
        QVERIFY(!registry.providerDetails(QStringLiteral("gemini")).value(QStringLiteral("supportsEffort")).toBool());
        QVERIFY(registry.providerDetails(QStringLiteral("antigravity")).value(QStringLiteral("supportsEffort")).toBool());
        QVERIFY(registry.providerDetails(QStringLiteral("antigravity")).value(QStringLiteral("supportsJsonSchema")).toBool());

        QVERIFY(!registry.setActiveProvider(QStringLiteral("bogus")));
        QVERIFY(registry.completeOnboarding(QStringLiteral("claude")));
        QCOMPARE(registry.activeProvider(), QStringLiteral("claude"));
        QVERIFY(registry.configured());
        QVERIFY(!registry.needsOnboarding());
        QVERIFY(QFileInfo::exists(profileDir + QStringLiteral("/providers.ini")));

        // Reload persists active provider and onboarding completion.
        AgentProviderRegistry reloaded(profileDir, false);
        QCOMPARE(reloaded.activeProvider(), QStringLiteral("claude"));
        QVERIFY(reloaded.configured());
        QVERIFY(!reloaded.needsOnboarding());

        // Private mode reads saved provider but never writes changes to disk.
        AgentProviderRegistry priv(profileDir, true);
        QCOMPARE(priv.activeProvider(), QStringLiteral("claude"));
        QVERIFY(!priv.needsOnboarding());
        QVERIFY(priv.setActiveProvider(QStringLiteral("gemini")));
        QCOMPARE(priv.activeProvider(), QStringLiteral("gemini"));

        AgentProviderRegistry afterPrivate(profileDir, false);
        QCOMPARE(afterPrivate.activeProvider(), QStringLiteral("claude"));

        // Reset restores default and deletes providers.ini.
        afterPrivate.reset();
        QCOMPARE(afterPrivate.activeProvider(), QStringLiteral("codex"));
        QVERIFY(!afterPrivate.configured());
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/providers.ini")));
    }

    void browserOnlyChoiceSurvivesRestartWithoutSelectingAProvider() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto oldPath = qgetenv("PATH");
        const auto restorePath = qScopeGuard([&] { qputenv("PATH", oldPath); });
        qputenv("PATH", directory.path().toUtf8());
        const auto profile = directory.filePath("normal");
        AgentProviderRegistry first(profile, false);
        QVERIFY(first.needsOnboarding());
        QVERIFY(!first.completeOnboarding("codex"));
        QVERIFY(first.deferSetup());
        QVERIFY(!first.configured());
        QVERIFY(!first.needsOnboarding());

        AgentProviderRegistry second(profile, false);
        QVERIFY(second.setupDeferred());
        QVERIFY(!second.configured());
        QVERIFY(!second.needsOnboarding());
        AgentProviderRegistry other(directory.filePath("other"), false);
        QVERIFY(other.needsOnboarding());
        const auto tool = directory.filePath("claude");
        QVERIFY(writeExecutable(tool, "#!/bin/sh\nexit 0\n"));
        AgentProviderRegistry priv(profile, true);
        QVERIFY(!priv.deferSetup());
        QVERIFY(priv.completeOnboarding("claude"));
        QVERIFY(!priv.setupDeferred());
        QVERIFY(AgentProviderRegistry(profile, false).setupDeferred());

        second.refreshAvailability();
        QVERIFY(second.providerDetails("claude").value("installed").toBool());
        QVERIFY(QFile::remove(tool));
        QVERIFY(!second.completeOnboarding("claude"));
        QVERIFY(second.setupDeferred());
        QVERIFY(!second.providerDetails("claude").value("installed").toBool());
        QVERIFY(writeExecutable(tool, "#!/bin/sh\nexit 0\n"));
        QVERIFY(second.completeOnboarding("claude"));
        QVERIFY(!second.deferSetup());
        AgentProviderRegistry configured(profile, false);
        QVERIFY(configured.configured());
        QVERIFY(!configured.setupDeferred());
        QCOMPARE(configured.activeProvider(), QString("claude"));
        configured.reset();
        QVERIFY(configured.needsOnboarding());
        QVERIFY(!configured.setupDeferred());
    }

    void perProviderModelPrefsChatAndUsageIsolation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        ModelPrefs prefs(dir.path(), false);
        QVERIFY(prefs.saveDefaultsForProvider(QStringLiteral("codex"),
            {{QStringLiteral("model"), QStringLiteral("o3")}, {QStringLiteral("effort"), QStringLiteral("high")}}));
        QVERIFY(prefs.saveDefaultsForProvider(QStringLiteral("claude"),
            {{QStringLiteral("model"), QStringLiteral("opus")}, {QStringLiteral("effort"), QStringLiteral("medium")}}));
        QVERIFY(prefs.saveDefaultsForProvider(QStringLiteral("gemini"),
            {{QStringLiteral("model"), QStringLiteral("gemini-2.5-pro")}, {QStringLiteral("effort"), QStringLiteral("high")}}));
        QVERIFY(prefs.saveChatOptionsForProvider(QStringLiteral("chat-1"), QStringLiteral("claude"),
            {{QStringLiteral("model"), QStringLiteral("sonnet")}, {QStringLiteral("effort"), QStringLiteral("low")}}));

        // Verify strict per-provider separation and Gemini effort omission.
        QCOMPARE(prefs.effectiveOptionsForProvider(QStringLiteral("chat-1"), QStringLiteral("codex")).value(QStringLiteral("model")).toString(),
                 QStringLiteral("o3"));
        QCOMPARE(prefs.effectiveOptionsForProvider(QStringLiteral("chat-1"), QStringLiteral("claude")).value(QStringLiteral("model")).toString(),
                 QStringLiteral("sonnet"));
        QCOMPARE(prefs.effectiveOptionsForProvider(QStringLiteral("chat-1"), QStringLiteral("claude")).value(QStringLiteral("effort")).toString(),
                 QStringLiteral("low"));
        QCOMPARE(prefs.effectiveOptionsForProvider(QStringLiteral("chat-1"), QStringLiteral("gemini")).value(QStringLiteral("model")).toString(),
                 QStringLiteral("gemini-2.5-pro"));
        QVERIFY(prefs.effectiveOptionsForProvider(QStringLiteral("chat-1"), QStringLiteral("gemini")).value(QStringLiteral("effort")).toString().isEmpty());

        ModelPrefs reloaded(dir.path(), false);
        QCOMPARE(reloaded.defaultsForProvider(QStringLiteral("claude")).value(QStringLiteral("model")).toString(), QStringLiteral("opus"));
        QCOMPARE(reloaded.defaultsForProvider(QStringLiteral("gemini")).value(QStringLiteral("model")).toString(), QStringLiteral("gemini-2.5-pro"));
        QCOMPARE(reloaded.chatOptionsForProvider(QStringLiteral("chat-1"), QStringLiteral("claude")).value(QStringLiteral("model")).toString(),
                 QStringLiteral("sonnet"));

        // ChatHistory tags threads with provider and rejects unknown provider IDs.
        ChatHistory chats(dir.filePath(QStringLiteral("chats.ini")), true);
        const QString chatId = chats.appendExchange(QString(), QStringLiteral("Hi"), QStringLiteral("Hello"));
        QVERIFY(!chatId.isEmpty());
        QVERIFY(!chats.setProvider(chatId, QStringLiteral("not-a-provider")));
        QVERIFY(chats.setProvider(chatId, QStringLiteral("claude")));
        QCOMPARE(chats.chat(chatId).value(QStringLiteral("provider")).toString(), QStringLiteral("claude"));

        // Workspace tokenUsage attributes calls per provider.
        Workspace ws(dir.filePath(QStringLiteral("workspace.ini")));
        ws.recordTokenUsage(QStringLiteral("chat"), chatId, {
            {QStringLiteral("input_tokens"), 100}, {QStringLiteral("cached_input_tokens"), 10},
            {QStringLiteral("output_tokens"), 40}, {QStringLiteral("provider"), QStringLiteral("claude")}
        });
        ws.recordTokenUsage(QStringLiteral("chat"), chatId, {
            {QStringLiteral("input_tokens"), 200}, {QStringLiteral("cached_input_tokens"), 20},
            {QStringLiteral("output_tokens"), 50}, {QStringLiteral("provider"), QStringLiteral("gemini")}
        });
        const QVariantMap usage = ws.tokenUsage(7, chatId);
        const QVariantList providers = usage.value(QStringLiteral("providers")).toList();
        QCOMPARE(providers.size(), 2);
        QCOMPARE(providers.at(0).toMap().value(QStringLiteral("provider")).toString(), QStringLiteral("claude"));
        QCOMPARE(providers.at(0).toMap().value(QStringLiteral("input")).toLongLong(), 100);
        QCOMPARE(providers.at(1).toMap().value(QStringLiteral("provider")).toString(), QStringLiteral("gemini"));
        QCOMPARE(providers.at(1).toMap().value(QStringLiteral("output")).toLongLong(), 50);
    }

    void allThreeCliAdaptersRunAskResearchOperateAndDelegateWithCredentialIsolation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        const QString logPath = dir.filePath(QStringLiteral("invocations.jsonl"));
        QVERIFY(QDir().mkpath(binDir));

        QVERIFY(writeExecutable(binDir + QStringLiteral("/codex"), fakeCodexScript(logPath)));
        QVERIFY(writeExecutable(binDir + QStringLiteral("/claude"), fakeClaudeScript(logPath)));
        QVERIFY(writeExecutable(binDir + QStringLiteral("/gemini"), fakeGeminiScript(logPath)));
        QVERIFY(writeExecutable(binDir + QStringLiteral("/agy"), fakeAntigravityScript(logPath)));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        const QStringList isolatedVars{
            QStringLiteral("OPENAI_API_KEY"), QStringLiteral("CODEX_API_KEY"), QStringLiteral("OPENAI_ORG_ID"),
            QStringLiteral("ANTHROPIC_API_KEY"), QStringLiteral("ANTHROPIC_AUTH_TOKEN"), QStringLiteral("CLAUDE_API_KEY"),
            QStringLiteral("AWS_ACCESS_KEY_ID"), QStringLiteral("AWS_SECRET_ACCESS_KEY"),
            QStringLiteral("AWS_SESSION_TOKEN"), QStringLiteral("AWS_PROFILE"),
            QStringLiteral("GEMINI_API_KEY"), QStringLiteral("GOOGLE_API_KEY"),
            QStringLiteral("GOOGLE_APPLICATION_CREDENTIALS"), QStringLiteral("GOOGLE_CLOUD_PROJECT"),
            QStringLiteral("CLOUDSDK_AUTH_ACCESS_TOKEN"), QStringLiteral("GITHUB_TOKEN")
        };
        QMap<QString, QByteArray> savedVars;
        for (const QString &name : isolatedVars) {
            savedVars.insert(name, qgetenv(name.toLatin1().constData()));
            qputenv(name.toLatin1().constData(), "secret-must-not-leak");
        }
        const auto restoreEnv = qScopeGuard([oldPath, savedVars]() {
            qputenv("PATH", oldPath);
            for (auto it = savedVars.constBegin(); it != savedVars.constEnd(); ++it) {
                if (it.value().isNull())
                    qunsetenv(it.key().toLatin1().constData());
                else
                    qputenv(it.key().toLatin1().constData(), it.value());
            }
        });

        struct ProviderCase {
            QString id;
            QString model;
            QString effort;
            QString expectedAnswer;
            QString expectedClick;
            int expectedClickTarget;
            QString expectedPlan;
        };
        const QList<ProviderCase> cases{
            {QStringLiteral("codex"), QStringLiteral("gpt-5.4"), QStringLiteral("high"),
             QStringLiteral("Codex answer"), QStringLiteral("Codex click"), 2, QStringLiteral("Codex delegated plan")},
            {QStringLiteral("claude"), QStringLiteral("sonnet"), QStringLiteral("high"),
             QStringLiteral("Claude answer"), QStringLiteral("Claude click"), 3, QStringLiteral("Claude delegated plan")},
            {QStringLiteral("gemini"), QStringLiteral("gemini-2.5-pro"), QString(),
             QStringLiteral("Gemini answer"), QStringLiteral("Gemini click"), 4, QStringLiteral("Gemini delegated plan")},
            {QStringLiteral("antigravity"), QStringLiteral("gemini-4-neon-medium"), QStringLiteral("high"),
             QStringLiteral("Antigravity answer"), QStringLiteral("Antigravity click"), 5, QStringLiteral("Antigravity delegated plan")},
        };

        for (const ProviderCase &tc : cases) {
            // 1. Ask + result_table + tokenUsage attribution
            {
                Backend backend;
                QSignalSpy done(&backend, &Backend::completed);
                QSignalSpy usageSpy(&backend, &Backend::tokenUsage);
                backend.askWithContext({
                    {"question", "Compare items"},
                    {"provider", tc.id},
                    {"model", tc.model},
                    {"effort", tc.effort},
                    {"result_table", true}
                });
                QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
                QVERIFY2(backend.succeeded(), qPrintable(tc.id + ": " + backend.answer()));
                QCOMPARE(backend.provider(), tc.id);
                QCOMPARE(backend.answer(), tc.expectedAnswer);
                QCOMPARE(backend.resultTable().value(QStringLiteral("rows")).toList().size(), 1);
                QCOMPARE(usageSpy.size(), 1);
                QCOMPARE(usageSpy.first().at(2).toMap().value(QStringLiteral("provider")).toString(), tc.id);
                QVERIFY(usageSpy.first().at(2).toMap().value(QStringLiteral("input_tokens")).toLongLong() > 0);
            }

            // 2. Operate
            {
                Backend backend;
                QSignalSpy done(&backend, &Backend::completed);
                backend.askWithContext({
                    {"question", "Click the filter"},
                    {"provider", tc.id},
                    {"model", tc.model},
                    {"operate_tab", true},
                    {"browser_state", QJsonObject{{"page", "https://store.example"}}}
                });
                QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
                QVERIFY(backend.succeeded());
                QCOMPARE(backend.answer(), tc.expectedClick);
                QCOMPARE(backend.action().value(QStringLiteral("kind")).toString(), QStringLiteral("click"));
                QCOMPARE(backend.action().value(QStringLiteral("target")).toInt(), tc.expectedClickTarget);
            }

            // 3. Delegate plan
            {
                Backend backend;
                QSignalSpy done(&backend, &Backend::completed);
                backend.askWithContext({
                    {"question", "Compare deals on two sites"},
                    {"provider", tc.id},
                    {"browser_role", "plan"}
                });
                QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
                QVERIFY(backend.succeeded());
                QCOMPARE(backend.answer(), tc.expectedPlan);
                QCOMPARE(backend.assignments().size(), 2);
            }

            // 4. ResearchGroup
            {
                ResearchGroup group;
                QSignalSpy ready(&group, &ResearchGroup::ready);
                group.start(QStringLiteral("Best deals"), QString(), QString(), QString(), {
                    {QStringLiteral("provider"), tc.id},
                    {QStringLiteral("model"), tc.model},
                    {QStringLiteral("effort"), tc.effort},
                });
                QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 10000);
                const QJsonArray reports = ready.first().at(0).toJsonArray();
                QCOMPARE(reports.size(), 2);
                QVERIFY(reports.at(0).toObject().value(QStringLiteral("completed")).toBool());
                QVERIFY(reports.at(1).toObject().value(QStringLiteral("completed")).toBool());
            }
        }

        // Direct sanitizedEnvironment check: keeps baseline keys while stripping provider/cloud auth.
        const QProcessEnvironment cleanEnv = AgentProvider::sanitizedEnvironment();
        QVERIFY(cleanEnv.contains(QStringLiteral("PATH")));
        for (const QString &name : isolatedVars)
            QVERIFY2(!cleanEnv.contains(name), qPrintable(QStringLiteral("Env leaked: ") + name));

        // Verify zero API keys leaked to ANY child process and verify provider-specific flags.
        const QList<QJsonObject> logs = readLogLines(logPath);
        QCOMPARE(logs.size(), 20); // 5 calls x 4 providers (Ask, Operate, Delegate, 2x Research)
        bool sawClaudeWebSearch = false;
        bool sawClaudeToolsDisabled = false;
        bool sawGeminiModel = false;
        bool sawAgyFlags = false;
        for (const QJsonObject &entry : logs) {
            QVERIFY2(entry.value(QStringLiteral("leaked")).toArray().isEmpty(),
                     qPrintable(QStringLiteral("Credential env vars leaked to ") + entry.value(QStringLiteral("bin")).toString()));
            const QString bin = entry.value(QStringLiteral("bin")).toString();
            const QVariantList argv = entry.value(QStringLiteral("argv")).toArray().toVariantList();
            if (bin == QStringLiteral("claude")) {
                QVERIFY(argv.contains(QStringLiteral("--json-schema")));
                QVERIFY(argv.contains(QStringLiteral("--no-session-persistence")));
                if (argv.contains(QStringLiteral("WebSearch")))
                    sawClaudeWebSearch = true;
                else
                    sawClaudeToolsDisabled = true;
            }
            if (bin == QStringLiteral("gemini") && argv.contains(QStringLiteral("gemini-2.5-pro")))
                sawGeminiModel = true;
            if (bin == QStringLiteral("agy")) {
                QVERIFY(argv.contains(QStringLiteral("--input-format")));
                QVERIFY(argv.contains(QStringLiteral("--output-format")));
                QVERIFY(argv.contains(QStringLiteral("stream-json")));
                QVERIFY(argv.contains(QStringLiteral("--json-schema")));
                QVERIFY(argv.contains(QStringLiteral("--disable-slash-commands")));
                QVERIFY(argv.contains(QStringLiteral("--sandbox")));
                QVERIFY(!argv.contains(QStringLiteral("-p")));
                QVERIFY(!argv.contains(QStringLiteral("-")));
                const QString consumedPrompt = entry.value(QStringLiteral("prompt")).toString();
                QVERIFY(!consumedPrompt.trimmed().isEmpty());
                QVERIFY2(consumedPrompt.contains(QStringLiteral("Compare items"))
                    || consumedPrompt.contains(QStringLiteral("Click the filter"))
                    || consumedPrompt.contains(QStringLiteral("Compare deals on two sites"))
                    || consumedPrompt.contains(QStringLiteral("Best deals")),
                    qPrintable(QStringLiteral("Unexpected agy prompt: ") + consumedPrompt.left(120)));
                if (argv.contains(QStringLiteral("gemini-4-neon-medium")) && argv.contains(QStringLiteral("high")))
                    sawAgyFlags = true;
            }
        }
        QVERIFY(sawClaudeWebSearch);
        QVERIFY(sawClaudeToolsDisabled);
        QVERIFY(sawGeminiModel);
        QVERIFY(sawAgyFlags);

        // Verify Antigravity error envelopes (both stream-json and direct json) report the error cleanly.
        const AgentProvider::ParsedReply agyStreamErr = AgentProvider::parseStdoutReply(
            QStringLiteral("antigravity"),
            QByteArrayLiteral("{\"event\":\"init\",\"conversation_id\":\"c1\",\"init\":{}}\n"
                              "{\"event\":\"result\",\"result\":{\"status\":\"ERROR\",\"response\":\"\",\"error\":\"Quota exceeded\",\"usage\":{\"input_tokens\":10,\"cache_read_tokens\":2,\"output_tokens\":0}}}\n"));
        QVERIFY(!agyStreamErr.ok);
        QCOMPARE(agyStreamErr.error, QStringLiteral("Quota exceeded"));
        QCOMPARE(agyStreamErr.usage.value(QStringLiteral("cached_input_tokens")).toInteger(), 2);

        const AgentProvider::ParsedReply agyDirectErr = AgentProvider::parseStdoutReply(
            QStringLiteral("antigravity"),
            QByteArrayLiteral("AGY_ERROR: {\"status\":\"DEADLINE_EXCEEDED\"}\n"
                              "{\"status\":\"ERROR\",\"response\":\"\",\"error\":\"Deadline exceeded\",\"usage\":{\"input_tokens\":10,\"cache_read_tokens\":2,\"output_tokens\":0}}\n"));
        QVERIFY(!agyDirectErr.ok);
        QCOMPARE(agyDirectErr.error, QStringLiteral("Deadline exceeded"));
        QCOMPARE(agyDirectErr.usage.value(QStringLiteral("cached_input_tokens")).toInteger(), 2);
    }

    void noSilentFallbackWhenSelectedProviderMissingOrFails() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        const QString codexCalledFlag = dir.filePath(QStringLiteral("codex-was-called"));
        QVERIFY(QDir().mkpath(binDir));

        // Only codex is installed; if it is ever called, create a sentinel file.
        const QByteArray codexSentinel = QStringLiteral(
            "#!/bin/sh\ntouch '%1'\nexit 0\n").arg(codexCalledFlag).toUtf8();
        QVERIFY(writeExecutable(binDir + QStringLiteral("/codex"), codexSentinel));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8());
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        // Missing claude must fail cleanly and never invoke codex.
        {
            Backend backend;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({{"question", "Hello"}, {"provider", "claude"}});
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY(!backend.succeeded());
            QVERIFY(backend.answer().contains(QStringLiteral("Claude Code")));
            QVERIFY(!QFileInfo::exists(codexCalledFlag));
        }

        // Missing gemini must fail cleanly and never invoke codex.
        {
            Backend backend;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({{"question", "Hello"}, {"provider", "gemini"}});
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY(!backend.succeeded());
            QVERIFY(backend.answer().contains(QStringLiteral("Gemini CLI")));
            QVERIFY(!QFileInfo::exists(codexCalledFlag));
        }

        // Unknown provider fails explicitly without launching anything.
        {
            Backend backend;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({{"question", "Hello"}, {"provider", "mystery-cli"}});
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY(!backend.succeeded());
            QVERIFY(!QFileInfo::exists(codexCalledFlag));
        }

        // Failing claude binary fails cleanly and never falls back to codex.
        QVERIFY(writeExecutable(binDir + QStringLiteral("/claude"), "#!/bin/sh\nexit 1\n"));
        {
            Backend backend;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({{"question", "Hello"}, {"provider", "claude"}});
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY(!backend.succeeded());
            QVERIFY(backend.answer().contains(QStringLiteral("Claude Code")));
            QVERIFY(!QFileInfo::exists(codexCalledFlag));
        }
    }

    void legacyChatsDefaultToCodexProvider() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString chatsPath = dir.filePath(QStringLiteral("chats.ini"));
        const QString legacyId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString emptyDraftId = QUuid::createUuid().toString(QUuid::WithoutBraces);

        // Write a pre-multi-provider chat entry with turns and NO provider key, plus an empty draft.
        {
            QSettings raw(chatsPath, QSettings::IniFormat);
            raw.setValue(QStringLiteral("threads/") + legacyId, QVariantMap{
                {QStringLiteral("id"), legacyId},
                {QStringLiteral("title"), QStringLiteral("Legacy Codex conversation")},
                {QStringLiteral("turns"), QVariantList{
                    QVariantMap{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("text"), QStringLiteral("Hi")}},
                    QVariantMap{{QStringLiteral("role"), QStringLiteral("assistant")}, {QStringLiteral("text"), QStringLiteral("Hello")}},
                }},
                {QStringLiteral("archived"), false},
                {QStringLiteral("updated"), qint64(1000)}
            });
            raw.setValue(QStringLiteral("threads/") + emptyDraftId, QVariantMap{
                {QStringLiteral("id"), emptyDraftId},
                {QStringLiteral("title"), QStringLiteral("Fresh draft")},
                {QStringLiteral("turns"), QVariantList{}},
                {QStringLiteral("draft"), QStringLiteral("unsent")},
                {QStringLiteral("archived"), false},
                {QStringLiteral("updated"), qint64(2000)}
            });
            raw.sync();
        }

        ChatHistory history(chatsPath, true);
        QCOMPARE(history.chat(legacyId).value(QStringLiteral("provider")).toString(), QStringLiteral("codex"));
        QCOMPARE(history.chat(emptyDraftId).value(QStringLiteral("provider")).toString(), QString());

        const QVariantList listed = history.searchFiltered(QString(), false, false, QString(), false, false);
        bool sawLegacy = false;
        bool sawEmpty = false;
        for (const QVariant &entry : listed) {
            const QVariantMap map = entry.toMap();
            if (map.value(QStringLiteral("id")).toString() == legacyId) {
                QCOMPARE(map.value(QStringLiteral("provider")).toString(), QStringLiteral("codex"));
                sawLegacy = true;
            }
            if (map.value(QStringLiteral("id")).toString() == emptyDraftId) {
                QCOMPARE(map.value(QStringLiteral("provider")).toString(), QString());
                sawEmpty = true;
            }
        }
        QVERIFY(sawLegacy);
        QVERIFY(sawEmpty);
    }

    void meetingsSummarizeUsesSelectedProviderAndModel() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        const QString logPath = dir.filePath(QStringLiteral("meetings-invocations.jsonl"));
        QVERIFY(QDir().mkpath(binDir));
        QVERIFY(writeExecutable(binDir + QStringLiteral("/codex"), fakeCodexScript(logPath)));
        QVERIFY(writeExecutable(binDir + QStringLiteral("/claude"), fakeClaudeScript(logPath)));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        const QString meetingsDir = dir.filePath(QStringLiteral("meetings"));
        const QString meetingId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const QString recordDir = QDir(meetingsDir).filePath(meetingId);
        QVERIFY(QDir().mkpath(recordDir));
        {
            QFile tf(QDir(recordDir).filePath(QStringLiteral("transcript.txt")));
            QVERIFY(tf.open(QIODevice::WriteOnly | QIODevice::Truncate));
            tf.write("Alice: Let's ship Monday.\nBob: Agreed, I will verify Linux build.\n");
        }
        {
            QSettings ms(QDir(meetingsDir).filePath(QStringLiteral("meetings.ini")), QSettings::IniFormat);
            ms.setValue(QStringLiteral("records"), QVariantList{QVariantMap{
                {QStringLiteral("id"), meetingId},
                {QStringLiteral("title"), QStringLiteral("Release Sync")},
                {QStringLiteral("state"), QStringLiteral("transcribed")}
            }});
            ms.sync();
        }

        Workspace workspace(dir.filePath(QStringLiteral("workspace.ini")));
        AgentProviderRegistry providers(dir.path(), false);
        QVERIFY(providers.setActiveProvider(QStringLiteral("claude")));
        ModelPrefs prefs(dir.path(), false);
        QVERIFY(prefs.saveDefaultsForProvider(QStringLiteral("claude"), {
            {QStringLiteral("model"), QStringLiteral("sonnet")},
            {QStringLiteral("effort"), QStringLiteral("high")}
        }));

        Meetings meetings(workspace, meetingsDir, true);
        meetings.setProviderRegistry(&providers);
        meetings.setModelPrefs(&prefs);
        meetings.summarize(meetingId);

        QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QStringLiteral("idle"), 10000);
        const QList<QJsonObject> logs = readLogLines(logPath);
        QCOMPARE(logs.size(), 1);
        QCOMPARE(logs.first().value(QStringLiteral("bin")).toString(), QStringLiteral("claude"));
        QVERIFY(logs.first().value(QStringLiteral("argv")).toArray().toVariantList().contains(QStringLiteral("sonnet")));
        QVERIFY(!workspace.reports().isEmpty());
    }

    void liveOperateForm_data() {
        QTest::addColumn<QString>("provider");
        for (const auto &id : AgentProvider::cliProviderIds())
            QTest::newRow(qPrintable(id)) << id;
    }

    void liveOperateForm() {
        QFETCH(QString, provider);
        if (!qEnvironmentVariable("WAYPOINT_LIVE_FORM").split(',').contains(provider))
            QSKIP("Opt in with WAYPOINT_LIVE_FORM and the specific provider IDs.");
        QVERIFY(AgentProvider::isInstalled(provider));
        Backend backend;
        QSignalSpy completed(&backend, &Backend::completed);
        QSignalSpy usage(&backend, &Backend::tokenUsage);
        const QString url = "https://example.invalid/waypoint-form";
        QJsonObject request{{"provider", provider}, {"operate_tab", true}, {"operate_session", "sample"},
                            {"page", url}, {"question", "Fill the two fields in order. Set City to Turku, then Color "
                             "to blue. Once both are filled return done. Never submit the form."}};
        // The entire page is synthetic. No proposal is executed on a real site.
        QJsonArray steps;
        for (int i = 0; i < 3; ++i) {
            const auto city = i > 0 ? "Turku" : "";
            const auto color = i > 1 ? "blue" : "";
            const QJsonArray controls{
                QJsonObject{{"id", 1}, {"kind", "type"}, {"label", "City"}, {"value", city}},
                QJsonObject{{"id", 2}, {"kind", "type"}, {"label", "Color"}, {"value", color}}};
            request["browser_state"] = QJsonObject{{"page", url}, {"text", "Sample form"}, {"controls", controls},
                                                     {"steps", steps}, {"remaining", 3 - i}};
            QElapsedTimer clock;
            clock.start();
            usage.clear();
            backend.askWithContext(request);
            if (completed.size() == i)
                QVERIFY(completed.wait(130000));
            QCOMPARE(completed.size(), i + 1);
            const auto stats = usage.isEmpty() ? QVariantMap{} : usage.last().last().toMap();
            qInfo("step=%d elapsed_ms=%lld cached_input=%lld", i + 1, static_cast<long long>(clock.elapsed()),
                  stats.value("cached_input_tokens", -1).toLongLong());
            QVERIFY2(backend.succeeded(), "Provider did not return a valid response");
            const auto action = backend.action();
            QCOMPARE(action.value("kind").toString(), i == 2 ? QString("done") : QString("type"));
            if (i < 2) {
                QCOMPARE(action.value("target").toInt(), i + 1);
                QCOMPARE(action.value("value").toString(), i == 0 ? QString("Turku") : QString("blue"));
                steps.append(i == 0 ? "Typed Turku into City" : "Typed blue into Color");
            }
        }
    }

    void liveAntigravitySmokeTest() {
        if (qEnvironmentVariable("WAYPOINT_LIVE_AGY") != QStringLiteral("1"))
            QSKIP("Set WAYPOINT_LIVE_AGY=1 to run the opt-in live agy CLI smoke test.");
        if (!AgentProvider::isInstalled(QStringLiteral("antigravity")))
            QSKIP("agy binary is not installed on PATH.");

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray schemaBytes = QByteArrayLiteral(
            "{\"type\":\"object\",\"properties\":{\"answer\":{\"type\":\"string\"}},"
            "\"required\":[\"answer\"],\"additionalProperties\":false}");
        const QString schemaPath = dir.filePath(QStringLiteral("schema.json"));
        QFile sf(schemaPath);
        QVERIFY(sf.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(sf.write(schemaBytes), schemaBytes.size());
        sf.close();

        const AgentProvider::Invocation inv = AgentProvider::prepareInvocation(
            QStringLiteral("antigravity"),
            QStringLiteral("Reply with exactly the word WAYPOINT_OK in the answer field."),
            schemaBytes,
            schemaPath,
            QString(),
            false,
            QStringLiteral("gemini-4-hydrogen-low"),
            QString());
        QVERIFY(inv.valid);

        QProcess proc;
        proc.setProcessEnvironment(AgentProvider::sanitizedEnvironment());
        proc.start(inv.program, inv.arguments);
        QVERIFY2(proc.waitForStarted(5000), qPrintable(proc.errorString()));
        proc.write(inv.stdinPayload);
        proc.closeWriteChannel();
        QVERIFY2(proc.waitForFinished(60000), "Live agy smoke test timed out");
        const QByteArray stdoutData = proc.readAllStandardOutput();
        const QByteArray stderrData = proc.readAllStandardError();
        QVERIFY2(proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0,
                 qPrintable(QStringLiteral("agy failed (code %1): %2").arg(proc.exitCode()).arg(QString::fromUtf8(stderrData))));

        const AgentProvider::ParsedReply parsed = AgentProvider::parseStdoutReply(
            QStringLiteral("antigravity"), stdoutData);
        QVERIFY2(parsed.ok, qPrintable(parsed.error + QStringLiteral(" | stdout: ") + QString::fromUtf8(stdoutData)));
        QVERIFY2(parsed.reply.value(QStringLiteral("answer")).toString().contains(QStringLiteral("WAYPOINT_OK")),
                 qPrintable(QStringLiteral("Unexpected live agy answer: ") + parsed.reply.value(QStringLiteral("answer")).toString()));
    }

    void antigravityStreamActivityAndResearchGroupProgress() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(binDir));

        const QByteArray streamingAgy = QByteArrayLiteral(
            "#!/usr/bin/env python3\n"
            "import json, sys, time\n"
            "prompt = sys.stdin.read()\n"
            "def emit(obj):\n"
            "    sys.stdout.write(json.dumps(obj) + '\\n')\n"
            "    sys.stdout.flush()\n"
            "emit({'event': 'init', 'conversation_id': 'c-prog', 'init': {}})\n"
            "time.sleep(0.05)\n"
            "emit({'event': 'step_update', 'step_update': {'step_index': 1, 'state': 'RUNNING', 'step_type': 'tool', 'tool_name': 'search_web'}})\n"
            "time.sleep(0.05)\n"
            "emit({'event': 'step_update', 'step_update': {'step_index': 1, 'state': 'DONE', 'step_type': 'tool', 'tool_name': 'search_web'}})\n"
            "time.sleep(0.05)\n"
            "emit({'event': 'step_update', 'step_update': {'step_index': 2, 'state': 'RUNNING', 'step_type': 'tool', 'tool_name': 'search_web'}})\n"
            "time.sleep(0.05)\n"
            "emit({'event': 'step_update', 'step_update': {'step_index': 3, 'state': 'RUNNING', 'step_type': 'tool', 'tool_name': 'fetch_page'}})\n"
            "time.sleep(0.05)\n"
            "emit({'event': 'step_update', 'step_update': {'step_index': 4, 'state': 'RUNNING', 'step_type': 'agent_response'}})\n"
            "time.sleep(0.05)\n"
            "payload = {'answer': 'Streamed reply', 'open_url': '', 'find_text': '', 'action': {'kind': 'done', 'target': 0, 'value': ''}}\n"
            "emit({'event': 'result', 'result': {'conversation_id': 'c-prog', 'status': 'SUCCESS', 'structured_output': payload, 'response': json.dumps(payload), 'usage': {'input_tokens': 50, 'output_tokens': 20}}})\n");
        QVERIFY(writeExecutable(binDir + QStringLiteral("/agy"), streamingAgy));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        // 1. Backend live activity tracking and clean reset
        {
            Backend backend;
            QCOMPARE(backend.activity(), QString());
            QCOMPARE(backend.elapsedSeconds(), 0);

            QStringList observed;
            connect(&backend, &Backend::changed, this, [&backend, &observed] {
                const QString act = backend.activity();
                if (!act.isEmpty() && (observed.isEmpty() || observed.last() != act))
                    observed.append(act);
            });

            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({
                {"question", "Test streaming progress"},
                {"provider", "antigravity"},
                {"research", true}
            });
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
            QVERIFY(backend.succeeded());
            QCOMPARE(backend.answer(), QStringLiteral("Streamed reply"));
            QCOMPARE(backend.activity(), QString());
            QCOMPARE(backend.elapsedSeconds(), 0);

            QVERIFY2(observed.contains(QStringLiteral("Waiting for Antigravity…")), qPrintable(observed.join(" | ")));
            QVERIFY2(observed.contains(QStringLiteral("Connected to Antigravity…")), qPrintable(observed.join(" | ")));
            QVERIFY2(observed.contains(QStringLiteral("Searching the web (1)…")), qPrintable(observed.join(" | ")));
            QVERIFY2(observed.contains(QStringLiteral("Searching the web (2)…")), qPrintable(observed.join(" | ")));
            QVERIFY2(!observed.contains(QStringLiteral("Searching the web (3)…")), qPrintable(observed.join(" | ")));
            QVERIFY2(observed.contains(QStringLiteral("Running fetch_page…")), qPrintable(observed.join(" | ")));
            QVERIFY2(observed.contains(QStringLiteral("Drafting reply…")), qPrintable(observed.join(" | ")));
        }

        // 2. ResearchGroup live combined activity and clean reset
        {
            ResearchGroup group;
            QCOMPARE(group.activity(), QString());
            QCOMPARE(group.elapsedSeconds(), 0);

            QStringList groupObserved;
            connect(&group, &ResearchGroup::changed, this, [&group, &groupObserved] {
                const QString act = group.activity();
                if (!act.isEmpty() && (groupObserved.isEmpty() || groupObserved.last() != act))
                    groupObserved.append(act);
            });

            QSignalSpy ready(&group, &ResearchGroup::ready);
            group.start(QStringLiteral("Research progress check"), QString(), QString(), QString(), {
                {QStringLiteral("provider"), QStringLiteral("antigravity")}
            });
            QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 10000);
            QCOMPARE(group.activity(), QString());
            QCOMPARE(group.elapsedSeconds(), 0);
            bool sawSearchActivity = false;
            for (const QString &entry : groupObserved) {
                if (entry.contains(QStringLiteral("Primary:"))
                        && entry.contains(QStringLiteral("Independent:"))
                        && entry.contains(QStringLiteral("Searching the web"))) {
                    sawSearchActivity = true;
                    break;
                }
            }
            QVERIFY2(sawSearchActivity, qPrintable(groupObserved.join(" | ")));
        }
    }

    void autoModeRoutingPromptAndSchemaContract() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        const QString capturePath = dir.filePath(QStringLiteral("auto-capture.json"));
        QVERIFY(QDir().mkpath(binDir));

        const QString script = QStringLiteral(
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "CAPTURE = ") + jsonQuote(capturePath) + QStringLiteral("\n"
            "argv = sys.argv[1:]\n"
            "schema_path = argv[argv.index('--json-schema') + 1]\n"
            "with open(schema_path, 'r', encoding='utf-8') as sf:\n"
            "    schema = json.load(sf)\n"
            "prompt = ''\n"
            "for line in sys.stdin.read().splitlines():\n"
            "    if not line.strip():\n"
            "        continue\n"
            "    ev = json.loads(line)\n"
            "    if ev.get('event') == 'user':\n"
            "        prompt = (ev.get('message') or {}).get('content', '')\n"
            "with open(CAPTURE, 'w', encoding='utf-8') as cf:\n"
            "    json.dump({'prompt': prompt, 'schema': schema}, cf)\n"
            "payload = {\n"
            "    'answer': 'Would you like a quick research comparison or 3 live tabs with parallel workers?',\n"
            "    'open_url': '', 'find_text': '',\n"
            "    'action': {'kind': 'done', 'target': 0, 'value': ''},\n"
            "    'assignments': [], 'route': 'answer'\n"
            "}\n"
            "print(json.dumps({'event': 'result', 'result': {'status': 'SUCCESS', 'structured_output': payload, 'response': json.dumps(payload)}}))\n");
        QVERIFY(writeExecutable(binDir + QStringLiteral("/agy"), script.toUtf8()));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        Backend backend;
        QSignalSpy done(&backend, &Backend::completed);
        backend.askWithContext({
            {"question", "Compare three laptops for Linux"},
            {"provider", "antigravity"},
            {"browser_role", "auto"}
        });
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
        QVERIFY(backend.succeeded());
        QCOMPARE(backend.route(), QStringLiteral("answer"));

        QFile cf(capturePath);
        QVERIFY(cf.open(QIODevice::ReadOnly));
        const QJsonObject captured = QJsonDocument::fromJson(cf.readAll()).object();
        const QString prompt = captured.value(QStringLiteral("prompt")).toString();
        QVERIFY(prompt.contains(QStringLiteral("route directly to operate without asking first")));
        QVERIFY(prompt.contains(QStringLiteral("route directly to research")));
        QVERIFY(prompt.contains(QStringLiteral("genuinely ambiguous between a quick research comparison and opening multiple live tabs with parallel workers")));
        QVERIFY(prompt.contains(QStringLiteral("brief clarifying question")));

        const QJsonArray routeEnum = captured.value(QStringLiteral("schema")).toObject()
            .value(QStringLiteral("properties")).toObject()
            .value(QStringLiteral("route")).toObject()
            .value(QStringLiteral("enum")).toArray();
        QCOMPARE(routeEnum.toVariantList(), QVariantList({
            QStringLiteral("answer"), QStringLiteral("operate"),
            QStringLiteral("research"), QStringLiteral("delegate")
        }));
    }

    void antigravityCompletesImmediatelyOnResultEventWithoutWaitingForShutdown() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(binDir));

        const QByteArray hangingTeardownAgy = QByteArrayLiteral(
            "#!/usr/bin/env python3\n"
            "import json, sys, time\n"
            "_ = sys.stdin.read()\n"
            "payload = {'answer': 'Fast teardown reply', 'open_url': '', 'find_text': '', 'action': {'kind': 'done', 'target': 0, 'value': ''}}\n"
            "sys.stdout.write(json.dumps({'event': 'init', 'conversation_id': 'c-fast', 'init': {}}) + '\\n')\n"
            "sys.stdout.write(json.dumps({\n"
            "    'event': 'result',\n"
            "    'result': {\n"
            "        'conversation_id': 'c-fast',\n"
            "        'status': 'SUCCESS',\n"
            "        'structured_output': payload,\n"
            "        'response': json.dumps(payload),\n"
            "        'usage': {'input_tokens': 88, 'cache_read_tokens': 12, 'output_tokens': 24}\n"
            "    }\n"
            "}) + '\\n')\n"
            "sys.stdout.flush()\n"
            "time.sleep(15)\n");
        QVERIFY(writeExecutable(binDir + QStringLiteral("/agy"), hangingTeardownAgy));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        Backend backend;
        QSignalSpy done(&backend, &Backend::completed);
        QSignalSpy usageSpy(&backend, &Backend::tokenUsage);
        QElapsedTimer timer;
        timer.start();
        backend.askWithContext({
            {"question", "Test fast teardown"},
            {"provider", "antigravity"}
        });
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 3000);
        const qint64 elapsedMs = timer.elapsed();
        QVERIFY2(elapsedMs < 3000, qPrintable(QStringLiteral("Took %1ms waiting for agy teardown").arg(elapsedMs)));
        QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
        QCOMPARE(backend.answer(), QStringLiteral("Fast teardown reply"));
        QCOMPARE(backend.activity(), QString());
        QCOMPARE(backend.elapsedSeconds(), 0);
        QCOMPARE(usageSpy.size(), 1);
        QCOMPARE(usageSpy.first().at(2).toMap().value(QStringLiteral("input_tokens")).toLongLong(), 88);
        QCOMPARE(usageSpy.first().at(2).toMap().value(QStringLiteral("cached_input_tokens")).toLongLong(), 12);
    }

    void antigravityRetainsTerminalResultAfterVerboseStepUpdates() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(binDir));

        const QByteArray verboseAgy = QByteArrayLiteral(
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "_ = sys.stdin.read()\n"
            "sys.stdout.write(json.dumps({'event': 'init', 'conversation_id': 'c-verbose', 'init': {}}) + '\\n')\n"
            "padding = 'x' * 1024\n"
            "for idx in range(600):\n"
            "    sys.stdout.write(json.dumps({\n"
            "        'event': 'step_update',\n"
            "        'step_update': {'step_index': idx, 'state': 'RUNNING', 'step_type': 'thinking', 'detail': padding}\n"
            "    }) + '\\n')\n"
            "payload = {'answer': 'Verbose terminal reply', 'open_url': '', 'find_text': '', 'action': {'kind': 'done', 'target': 0, 'value': ''}}\n"
            "sys.stdout.write(json.dumps({\n"
            "    'event': 'result',\n"
            "    'result': {\n"
            "        'conversation_id': 'c-verbose',\n"
            "        'status': 'SUCCESS',\n"
            "        'structured_output': payload,\n"
            "        'response': json.dumps(payload),\n"
            "        'usage': {'input_tokens': 120, 'output_tokens': 30}\n"
            "    }\n"
            "}) + '\\n')\n"
            "sys.stdout.flush()\n");
        QVERIFY(writeExecutable(binDir + QStringLiteral("/agy"), verboseAgy));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        Backend backend;
        QSignalSpy done(&backend, &Backend::completed);
        QSignalSpy usageSpy(&backend, &Backend::tokenUsage);
        backend.askWithContext({
            {"question", "Test verbose stream-json"},
            {"provider", "antigravity"}
        });
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
        QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
        QCOMPARE(backend.answer(), QStringLiteral("Verbose terminal reply"));
        QCOMPARE(usageSpy.size(), 1);
        QCOMPARE(usageSpy.first().at(2).toMap().value(QStringLiteral("input_tokens")).toLongLong(), 120);
    }

    void delegatedPlanPromptGuardsAgainst404UrlsAndSupportsResearch() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        const QString logPath = dir.filePath(QStringLiteral("plan-capture.jsonl"));
        QVERIFY(QDir().mkpath(binDir));

        const QString script = QStringLiteral(
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "LOG_PATH = ") + jsonQuote(logPath) + QStringLiteral("\n"
            "argv = sys.argv[1:]\n"
            "prompt = sys.stdin.read()\n"
            "with open(LOG_PATH, 'a', encoding='utf-8') as f:\n"
            "    f.write(json.dumps({'argv': argv, 'prompt': prompt}) + '\\n')\n"
            "payload = {\n"
            "    'answer': 'Verified plan',\n"
            "    'assignments': [\n"
            "        {'name': 'Sony', 'objective': 'Check WH-1000XM5 specs', 'url': 'https://www.sony.com/'},\n"
            "        {'name': 'Bose', 'objective': 'Check QC Ultra specs', 'url': 'https://www.bose.com/'}\n"
            "    ]\n"
            "}\n"
            "print(json.dumps({'type': 'result', 'is_error': False, 'structured_output': payload}))\n");
        QVERIFY(writeExecutable(binDir + QStringLiteral("/claude"), script.toUtf8()));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        // 1. Plan without research: warns against guessing deep 404 URLs, prefers stable site roots, tools disabled
        {
            Backend backend;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({
                {"question", "Compare Sony WH-1000XM5 and Bose QuietComfort Ultra"},
                {"provider", "claude"},
                {"browser_role", "plan"}
            });
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
            QVERIFY(backend.succeeded());
            QCOMPARE(backend.assignments().size(), 2);
        }

        // 2. Plan with research=true: enables live search (WebSearch) and instructs verifying real URLs
        {
            Backend backend;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({
                {"question", "Compare Sony WH-1000XM5 and Bose QuietComfort Ultra"},
                {"provider", "claude"},
                {"browser_role", "plan"},
                {"research", true}
            });
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
            QVERIFY(backend.succeeded());
            QCOMPARE(backend.assignments().size(), 2);
        }

        const QList<QJsonObject> logs = readLogLines(logPath);
        QCOMPARE(logs.size(), 2);

        const QString noResearchPrompt = logs.at(0).value(QStringLiteral("prompt")).toString();
        const QVariantList noResearchArgv = logs.at(0).value(QStringLiteral("argv")).toArray().toVariantList();
        QVERIFY(noResearchPrompt.contains(QStringLiteral("Never guess fragile deep product URL paths that may return 404")));
        QVERIFY(noResearchPrompt.contains(QStringLiteral("prefer stable site root URLs")));
        QVERIFY(!noResearchArgv.contains(QStringLiteral("WebSearch")));

        const QString researchPrompt = logs.at(1).value(QStringLiteral("prompt")).toString();
        const QVariantList researchArgv = logs.at(1).value(QStringLiteral("argv")).toArray().toVariantList();
        QVERIFY(researchPrompt.contains(QStringLiteral("Never guess fragile deep product URL paths that may return 404")));
        QVERIFY(researchPrompt.contains(QStringLiteral("Live web search is enabled for planning")));
        QVERIFY(researchPrompt.contains(QStringLiteral("verify real, working HTTP(S) starting URLs")));
        QVERIFY(researchArgv.contains(QStringLiteral("WebSearch")));
    }

    void httpProviderEndpointValidationSecretsAndPrivateIsolation() {
        // 1. Provider ID ordering keeps all 4 CLI providers first, then the 3 HTTP providers.
        QCOMPARE(AgentProvider::cliProviderIds(), QStringList({
            QStringLiteral("codex"), QStringLiteral("claude"),
            QStringLiteral("gemini"), QStringLiteral("antigravity")
        }));
        QCOMPARE(AgentProvider::httpProviderIds(), QStringList({
            QStringLiteral("openai-api"), QStringLiteral("anthropic-api"), QStringLiteral("gemini-api")
        }));
        QVERIFY(AgentProvider::isHttpProvider(QStringLiteral("openai-api")));
        QVERIFY(AgentProvider::isHttpProvider(QStringLiteral("anthropic-api")));
        QVERIFY(AgentProvider::isHttpProvider(QStringLiteral("gemini-api")));
        QVERIFY(!AgentProvider::isHttpProvider(QStringLiteral("codex")));

        // 2. Endpoint validation: allows https:// and loopback http:// only.
        QVERIFY(AgentProvider::isValidHttpEndpoint(QStringLiteral("https://api.openai.com/v1/chat/completions")));
        QVERIFY(AgentProvider::isValidHttpEndpoint(QStringLiteral("http://127.0.0.1:11434/v1/chat/completions")));
        QVERIFY(AgentProvider::isValidHttpEndpoint(QStringLiteral("http://localhost:1234/v1/chat/completions")));
        QVERIFY(AgentProvider::isValidHttpEndpoint(QStringLiteral("http://[::1]:8080/v1/chat/completions")));
        QString err;
        QVERIFY(!AgentProvider::isValidHttpEndpoint(QStringLiteral("http://example.com/v1/chat/completions"), &err));
        QVERIFY(!err.isEmpty());
        QVERIFY(!AgentProvider::isValidHttpEndpoint(QStringLiteral("file:///etc/passwd")));
        QVERIFY(!AgentProvider::isValidHttpEndpoint(QStringLiteral("ftp://127.0.0.1/api")));
        QVERIFY(!AgentProvider::isValidHttpEndpoint(QStringLiteral("https://user:secret@api.openai.com/v1/chat/completions")));

        // 3. Registry configuration, 0600 secret storage, masking, reload, and reset.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString profileDir = dir.filePath(QStringLiteral("profile"));
        QVERIFY(QDir().mkpath(profileDir));

        const QString secretKey = QStringLiteral("sk-super-secret-value-42");
        {
            AgentProviderRegistry reg(profileDir, false);
            // Remote HTTPS endpoint without key is not ready yet.
            QVERIFY(reg.configureHttpProvider(
                QStringLiteral("openai-api"),
                QStringLiteral("https://api.openai.com/v1/chat/completions"),
                QStringLiteral("gpt-4o-mini"),
                QString(),
                false));
            QVariantMap cfg = reg.httpProviderConfig(QStringLiteral("openai-api"));
            QCOMPARE(cfg.value(QStringLiteral("hasApiKey")).toBool(), false);
            QCOMPARE(cfg.value(QStringLiteral("requiresApiKey")).toBool(), true);
            QCOMPARE(cfg.value(QStringLiteral("configured")).toBool(), false);
            QVERIFY(!reg.completeOnboarding(QStringLiteral("openai-api")));

            // Invalid non-loopback HTTP URL rejected cleanly.
            QVERIFY(!reg.configureHttpProvider(
                QStringLiteral("openai-api"),
                QStringLiteral("http://example.com/v1/chat/completions"),
                QStringLiteral("gpt-4o-mini"),
                secretKey,
                false));
            QVERIFY(!reg.httpConfigError().isEmpty());

            // Configure with HTTPS + API key.
            QVERIFY(reg.configureHttpProvider(
                QStringLiteral("openai-api"),
                QStringLiteral("https://api.openai.com/v1/chat/completions"),
                QStringLiteral("gpt-4o"),
                secretKey,
                false));
            QVERIFY(reg.httpConfigError().isEmpty());
            cfg = reg.httpProviderConfig(QStringLiteral("openai-api"));
            QCOMPARE(cfg.value(QStringLiteral("hasApiKey")).toBool(), true);
            QCOMPARE(cfg.value(QStringLiteral("configured")).toBool(), true);
            QVERIFY(!cfg.contains(QStringLiteral("apiKey")));

            // Raw key must NEVER appear in providers(), providerDetails(), or providers.ini.
            const QByteArray providersJson = QJsonDocument::fromVariant(reg.providers()).toJson(QJsonDocument::Compact);
            QVERIFY(!providersJson.contains(secretKey.toUtf8()));
            const QByteArray detailsJson = QJsonDocument::fromVariant(reg.providerDetails(QStringLiteral("openai-api"))).toJson(QJsonDocument::Compact);
            QVERIFY(!detailsJson.contains(secretKey.toUtf8()));
            QFile providersIni(profileDir + QStringLiteral("/providers.ini"));
            QVERIFY(providersIni.open(QIODevice::ReadOnly));
            QVERIFY(!providersIni.readAll().contains(secretKey.toUtf8()));
            providersIni.close();

            // provider-secrets.ini must exist with owner-only 0600 permissions.
            const QString secretsPath = profileDir + QStringLiteral("/provider-secrets.ini");
            QVERIFY(QFileInfo::exists(secretsPath));
            const QFileDevice::Permissions perms = QFileInfo(secretsPath).permissions();
            QVERIFY(perms.testFlag(QFileDevice::ReadOwner));
            QVERIFY(perms.testFlag(QFileDevice::WriteOwner));
            QVERIFY(!perms.testFlag(QFileDevice::ReadGroup));
            QVERIFY(!perms.testFlag(QFileDevice::WriteGroup));
            QVERIFY(!perms.testFlag(QFileDevice::ReadOther));
            QVERIFY(!perms.testFlag(QFileDevice::WriteOther));

            QVERIFY(reg.completeOnboarding(QStringLiteral("openai-api")));
            QCOMPARE(reg.activeProvider(), QStringLiteral("openai-api"));
        }

        // Reload from disk verifies persistence.
        {
            AgentProviderRegistry reloaded(profileDir, false);
            QCOMPARE(reloaded.activeProvider(), QStringLiteral("openai-api"));
            QCOMPARE(reloaded.httpProviderConfig(QStringLiteral("openai-api")).value(QStringLiteral("hasApiKey")).toBool(), true);
            QCOMPARE(reloaded.httpProviderConfig(QStringLiteral("openai-api")).value(QStringLiteral("model")).toString(), QStringLiteral("gpt-4o"));
            const auto creds = reloaded.resolveHttpCredentials(QStringLiteral("openai-api"));
            QVERIFY(creds.valid);
            QCOMPARE(creds.apiKey, secretKey);

            // Private mode keeps modifications in memory and never touches disk.
            AgentProviderRegistry priv(profileDir, true);
            QVERIFY(priv.configureHttpProvider(
                QStringLiteral("anthropic-api"),
                QStringLiteral("https://api.anthropic.com/v1/messages"),
                QStringLiteral("claude-sonnet-4-6"),
                QStringLiteral("sk-ant-private-ephemeral"),
                false));
            QCOMPARE(priv.httpProviderConfig(QStringLiteral("anthropic-api")).value(QStringLiteral("hasApiKey")).toBool(), true);
            QVERIFY(priv.clearHttpApiKey(QStringLiteral("openai-api")));
            QCOMPARE(priv.httpProviderConfig(QStringLiteral("openai-api")).value(QStringLiteral("hasApiKey")).toBool(), false);

            // Disk state unchanged after private-mode edits.
            AgentProviderRegistry verifyDisk(profileDir, false);
            QCOMPARE(verifyDisk.httpProviderConfig(QStringLiteral("openai-api")).value(QStringLiteral("hasApiKey")).toBool(), true);
            QCOMPARE(verifyDisk.httpProviderConfig(QStringLiteral("anthropic-api")).value(QStringLiteral("hasApiKey")).toBool(), false);

            // Loopback Ollama endpoint works without an API key.
            QVERIFY(verifyDisk.clearHttpApiKey(QStringLiteral("openai-api")));
            QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/provider-secrets.ini")));
            QVERIFY(verifyDisk.configureHttpProvider(
                QStringLiteral("openai-api"),
                QStringLiteral("http://127.0.0.1:11434/v1/chat/completions"),
                QStringLiteral("llama3.2:latest"),
                QString(),
                true));
            QCOMPARE(verifyDisk.httpProviderConfig(QStringLiteral("openai-api")).value(QStringLiteral("requiresApiKey")).toBool(), false);
            QCOMPARE(verifyDisk.httpProviderConfig(QStringLiteral("openai-api")).value(QStringLiteral("configured")).toBool(), true);
            QVERIFY(verifyDisk.completeOnboarding(QStringLiteral("openai-api")));

            // Reset removes both providers.ini and provider-secrets.ini.
            verifyDisk.reset();
            QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/providers.ini")));
            QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/provider-secrets.ini")));
        }
    }

    void httpProvidersEndToEndOpenAiAnthropicGeminiAndErrorHandling() {
        struct CapturedRequest {
            QString method;
            QString path;
            QMap<QString, QString> headers;
            QByteArray body;
        };

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const quint16 port = server.serverPort();

        CapturedRequest lastReq;
        int nextStatus = 200;
        QByteArray nextResponseBody;
        bool holdConnection = false;
        int receivedCount = 0;

        connect(&server, &QTcpServer::newConnection, this, [&]() {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                connect(socket, &QTcpSocket::readyRead, this, [&, socket, buffer]() {
                    buffer->append(socket->readAll());
                    const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const QByteArray headerPart = buffer->left(headerEnd);
                    const QList<QByteArray> lines = headerPart.split('\n');
                    if (lines.isEmpty())
                        return;
                    const QList<QByteArray> reqLine = lines.first().trimmed().split(' ');
                    if (reqLine.size() < 2)
                        return;
                    QMap<QString, QString> headers;
                    qsizetype contentLength = 0;
                    for (qsizetype i = 1; i < lines.size(); ++i) {
                        const QByteArray line = lines.at(i).trimmed();
                        const qsizetype colon = line.indexOf(':');
                        if (colon > 0) {
                            const QString k = QString::fromLatin1(line.left(colon).trimmed().toLower());
                            const QString v = QString::fromUtf8(line.mid(colon + 1).trimmed());
                            headers.insert(k, v);
                            if (k == QStringLiteral("content-length"))
                                contentLength = v.toLongLong();
                        }
                    }
                    const QByteArray bodyPart = buffer->mid(headerEnd + 4);
                    if (bodyPart.size() < contentLength)
                        return;

                    lastReq.method = QString::fromLatin1(reqLine.at(0));
                    lastReq.path = QString::fromUtf8(reqLine.at(1));
                    lastReq.headers = headers;
                    lastReq.body = bodyPart.left(contentLength);
                    ++receivedCount;

                    if (holdConnection)
                        return;

                    const QByteArray resp =
                        "HTTP/1.1 " + QByteArray::number(nextStatus) + (nextStatus == 200 ? " OK\r\n" : " Error\r\n")
                        + "Content-Type: application/json\r\n"
                        + "Content-Length: " + QByteArray::number(nextResponseBody.size()) + "\r\n"
                        + "Connection: close\r\n\r\n"
                        + nextResponseBody;
                    socket->write(resp);
                    socket->flush();
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        AgentProviderRegistry registry(dir.path(), false);
        Backend backend;
        backend.setProviderRegistry(&registry);

        // 1. OpenAI-compatible (Ollama no-key style + structured JSON + usage + result_table)
        {
            QVERIFY(registry.configureHttpProvider(
                QStringLiteral("openai-api"),
                QStringLiteral("http://127.0.0.1:%1/v1/chat/completions").arg(port),
                QStringLiteral("llama3.2:latest"),
                QString(),
                true));
            const QJsonObject innerReply{
                {"answer", "Ollama local answer"},
                {"open_url", ""},
                {"find_text", ""},
                {"action", QJsonObject{{"kind", "done"}, {"target", 0}, {"value", ""}}},
                {"result_table", QJsonObject{
                    {"title", "Local Compare"},
                    {"columns", QJsonArray{"Model", "RAM"}},
                    {"rows", QJsonArray{QJsonObject{{"cells", QJsonArray{"Llama", "8GB"}}, {"url", ""}}}}
                }}
            };
            nextStatus = 200;
            nextResponseBody = QJsonDocument(QJsonObject{
                {"choices", QJsonArray{QJsonObject{
                    {"message", QJsonObject{{"role", "assistant"}, {"content", QString::fromUtf8(QJsonDocument(innerReply).toJson(QJsonDocument::Compact))}}}
                }}},
                {"usage", QJsonObject{
                    {"prompt_tokens", 120},
                    {"completion_tokens", 45},
                    {"prompt_tokens_details", QJsonObject{{"cached_tokens", 20}}}
                }}
            }).toJson(QJsonDocument::Compact);

            QSignalSpy done(&backend, &Backend::completed);
            QSignalSpy usageSpy(&backend, &Backend::tokenUsage);
            backend.askWithContext({
                {"question", "Compare local models"},
                {"provider", "openai-api"},
                {"result_table", true}
            });
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
            QCOMPARE(backend.answer(), QStringLiteral("Ollama local answer"));
            QCOMPARE(backend.resultTable().value(QStringLiteral("rows")).toList().size(), 1);
            QVERIFY(!lastReq.headers.contains(QStringLiteral("authorization")));
            const QJsonObject sentBody = QJsonDocument::fromJson(lastReq.body).object();
            QCOMPARE(sentBody.value(QStringLiteral("model")).toString(), QStringLiteral("llama3.2:latest"));
            QCOMPARE(sentBody.value(QStringLiteral("response_format")).toObject().value(QStringLiteral("type")).toString(), QStringLiteral("json_object"));
            QCOMPARE(usageSpy.size(), 1);
            const QVariantMap u = usageSpy.first().at(2).toMap();
            QCOMPARE(u.value(QStringLiteral("provider")).toString(), QStringLiteral("openai-api"));
            QCOMPARE(u.value(QStringLiteral("input_tokens")).toLongLong(), 120);
            QCOMPARE(u.value(QStringLiteral("cached_input_tokens")).toLongLong(), 20);
            QCOMPARE(u.value(QStringLiteral("output_tokens")).toLongLong(), 45);
        }

        // 2. OpenAI-compatible (Bearer key + plain text fallback)
        {
            const QString apiKey = QStringLiteral("sk-openai-bearer-test-999");
            QVERIFY(registry.configureHttpProvider(
                QStringLiteral("openai-api"),
                QStringLiteral("http://127.0.0.1:%1/v1/chat/completions").arg(port),
                QStringLiteral("gpt-4o-mini"),
                apiKey,
                false));
            nextStatus = 200;
            nextResponseBody = QJsonDocument(QJsonObject{
                {"choices", QJsonArray{QJsonObject{
                    {"message", QJsonObject{{"role", "assistant"}, {"content", "Plain text fallback answer"}}}
                }}}
            }).toJson(QJsonDocument::Compact);

            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({{"question", "Say hi"}, {"provider", "openai-api"}});
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
            QCOMPARE(backend.answer(), QStringLiteral("Plain text fallback answer"));
            QCOMPARE(lastReq.headers.value(QStringLiteral("authorization")), QStringLiteral("Bearer ") + apiKey);
        }

        // 3. Anthropic Messages API
        {
            const QString apiKey = QStringLiteral("sk-ant-test-key-123");
            QVERIFY(registry.configureHttpProvider(
                QStringLiteral("anthropic-api"),
                QStringLiteral("http://127.0.0.1:%1/v1/messages").arg(port),
                QStringLiteral("claude-sonnet-4-6"),
                apiKey,
                false));
            const QJsonObject innerReply{
                {"answer", "Anthropic HTTP answer"},
                {"open_url", ""},
                {"find_text", ""},
                {"action", QJsonObject{{"kind", "done"}, {"target", 0}, {"value", ""}}}
            };
            nextStatus = 200;
            nextResponseBody = QJsonDocument(QJsonObject{
                {"content", QJsonArray{QJsonObject{
                    {"type", "text"},
                    {"text", QString::fromUtf8(QJsonDocument(innerReply).toJson(QJsonDocument::Compact))}
                }}},
                {"usage", QJsonObject{
                    {"input_tokens", 80},
                    {"cache_read_input_tokens", 25},
                    {"output_tokens", 30}
                }}
            }).toJson(QJsonDocument::Compact);

            QSignalSpy done(&backend, &Backend::completed);
            QSignalSpy usageSpy(&backend, &Backend::tokenUsage);
            backend.askWithContext({{"question", "Hello Anthropic"}, {"provider", "anthropic-api"}});
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
            QCOMPARE(backend.answer(), QStringLiteral("Anthropic HTTP answer"));
            QCOMPARE(lastReq.headers.value(QStringLiteral("x-api-key")), apiKey);
            QCOMPARE(lastReq.headers.value(QStringLiteral("anthropic-version")), QStringLiteral("2023-06-01"));
            const QJsonObject sentBody = QJsonDocument::fromJson(lastReq.body).object();
            QCOMPARE(sentBody.value(QStringLiteral("model")).toString(), QStringLiteral("claude-sonnet-4-6"));
            QCOMPARE(sentBody.value(QStringLiteral("max_tokens")).toInt(), 4096);
            QCOMPARE(usageSpy.size(), 1);
            const QVariantMap u = usageSpy.first().at(2).toMap();
            QCOMPARE(u.value(QStringLiteral("provider")).toString(), QStringLiteral("anthropic-api"));
            QCOMPARE(u.value(QStringLiteral("input_tokens")).toLongLong(), 105);
            QCOMPARE(u.value(QStringLiteral("cached_input_tokens")).toLongLong(), 25);
            QCOMPARE(u.value(QStringLiteral("output_tokens")).toLongLong(), 30);
        }

        // 4. Gemini REST API (key in x-goog-api-key header, NEVER query param)
        {
            const QString apiKey = QStringLiteral("AIzaTestGeminiSecret789");
            QVERIFY(registry.configureHttpProvider(
                QStringLiteral("gemini-api"),
                QStringLiteral("http://127.0.0.1:%1/v1beta").arg(port),
                QStringLiteral("gemini-2.5-flash"),
                apiKey,
                false));
            const QJsonObject innerReply{
                {"answer", "Gemini REST answer"},
                {"open_url", ""},
                {"find_text", ""},
                {"action", QJsonObject{{"kind", "done"}, {"target", 0}, {"value", ""}}}
            };
            nextStatus = 200;
            nextResponseBody = QJsonDocument(QJsonObject{
                {"candidates", QJsonArray{QJsonObject{
                    {"content", QJsonObject{
                        {"parts", QJsonArray{QJsonObject{
                            {"text", QString::fromUtf8(QJsonDocument(innerReply).toJson(QJsonDocument::Compact))}
                        }}}
                    }}
                }}},
                {"usageMetadata", QJsonObject{
                    {"promptTokenCount", 150},
                    {"candidatesTokenCount", 60},
                    {"cachedContentTokenCount", 40}
                }}
            }).toJson(QJsonDocument::Compact);

            QSignalSpy done(&backend, &Backend::completed);
            QSignalSpy usageSpy(&backend, &Backend::tokenUsage);
            backend.askWithContext({{"question", "Hello Gemini"}, {"provider", "gemini-api"}});
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
            QCOMPARE(backend.answer(), QStringLiteral("Gemini REST answer"));
            QCOMPARE(lastReq.path, QStringLiteral("/v1beta/models/gemini-2.5-flash:generateContent"));
            QVERIFY(!lastReq.path.contains(QLatin1Char('?')));
            QVERIFY(!lastReq.path.contains(apiKey));
            QCOMPARE(lastReq.headers.value(QStringLiteral("x-goog-api-key")), apiKey);
            QCOMPARE(usageSpy.size(), 1);
            const QVariantMap u = usageSpy.first().at(2).toMap();
            QCOMPARE(u.value(QStringLiteral("provider")).toString(), QStringLiteral("gemini-api"));
            QCOMPARE(u.value(QStringLiteral("input_tokens")).toLongLong(), 150);
            QCOMPARE(u.value(QStringLiteral("cached_input_tokens")).toLongLong(), 40);
            QCOMPARE(u.value(QStringLiteral("output_tokens")).toLongLong(), 60);
        }

        // Reuse the loopback transport to inspect actual provider wire formats.
        for (const auto &provider : AgentProvider::httpProviderIds()) {
            const bool gemini = provider == "gemini-api";
            const bool openai = provider == "openai-api";
            const QString reply = R"({"answer":"Fill","action":{"kind":"type","target":1,"value":"A"}})";
            QJsonObject envelope;
            if (openai)
                envelope["choices"] = QJsonArray{QJsonObject{{"message", QJsonObject{{"content", reply}}}}};
            else if (gemini)
                envelope["candidates"] = QJsonArray{QJsonObject{{"content", QJsonObject{
                    {"parts", QJsonArray{QJsonObject{{"text", reply}}}}}}}};
            else
                envelope["content"] = QJsonArray{QJsonObject{{"type", "text"}, {"text", reply}}};
            nextResponseBody = QJsonDocument(envelope).toJson();
            QJsonObject request{{"provider", provider}, {"question", "Fill fields"},
                {"operate_session", "form"}, {"operate_tab", true}};
            QSignalSpy done(&backend, &Backend::completed);
            qsizetype fullSize = 0, firstBodySize = 0;
            QJsonValue firstSystem;
            for (int i = 0; i < 6; ++i) {
                if (i == 3)
                    backend.endOperateSession();
                request["private_mode"] = i >= 4;
                const QString text(10000, i < 2 ? 'x' : 'y');
                request["browser_state"] = QJsonObject{{"page", "https://example.test/"}, {"text", text},
                    {"steps", QJsonArray{i}}};
                backend.askWithContext(request);
                QTRY_COMPARE_WITH_TIMEOUT(done.count(), i + 1, 5000);
                QVERIFY2(backend.succeeded(), qPrintable(backend.answer()));
                const auto body = QJsonDocument::fromJson(lastReq.body).object();
                const auto system = gemini ? body.value("systemInstruction") : openai
                    ? body.value("messages").toArray().first() : body.value("system");
                if (!i)
                    firstSystem = system;
                else if (i < 4)
                    QCOMPARE(system, firstSystem);
                const auto messages = body.value(gemini ? "contents" : "messages").toArray();
                QCOMPARE(messages.size(), (openai ? 2 : 1) + (i < 3 ? i * 2 : 0));
                if (provider == "anthropic-api" && i < 4)
                    QCOMPARE(body.value("system").toArray().first().toObject().value("cache_control")
                        .toObject().value("type").toString(), QString("ephemeral"));
                const auto latest = messages.last().toObject();
                const auto prompt = (gemini ? latest.value("parts").toArray().first().toObject().value("text")
                                            : latest.value("content")).toString().toUtf8();
                const auto state = QJsonDocument::fromJson(prompt.mid(prompt.indexOf('\n') + 1))
                    .object().value("browser_state").toObject();
                QCOMPARE(state.value("steps").toArray(), QJsonArray{i});
                if (i == 0) {
                    fullSize = prompt.size();
                    firstBodySize = lastReq.body.size();
                }
                if (i == 1) {
                    QCOMPARE(messages.at(messages.size() - 2).toObject().value("role").toString(),
                             gemini ? QString("model") : QString("assistant"));
                    QVERIFY(state.value("text_unchanged").toBool());
                    QVERIFY(!state.contains("text"));
                    QVERIFY(fullSize - prompt.size() > 9900);
                    qInfo() << provider << "full_bytes=" << fullSize << "delta_bytes=" << prompt.size()
                            << "first_request_bytes=" << firstBodySize << "second_request_bytes=" << lastReq.body.size();
                } else {
                    QCOMPARE(state.value("text").toString(), text);
                }
            }
        }

        // 5. HTTP error handling redacts API key so it never leaks into UI messages
        {
            const QString leakedSecret = QStringLiteral("sk-openai-bearer-test-999");
            nextStatus = 401;
            nextResponseBody = QJsonDocument(QJsonObject{
                {"error", QJsonObject{{"message", QStringLiteral("Invalid API key: %1").arg(leakedSecret)}}}
            }).toJson(QJsonDocument::Compact);

            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({{"question", "Should fail"}, {"provider", "openai-api"}});
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY(!backend.succeeded());
            QVERIFY(backend.answer().contains(QStringLiteral("401")));
            QVERIFY2(!backend.answer().contains(leakedSecret), qPrintable(backend.answer()));
            QVERIFY(backend.answer().contains(QStringLiteral("[redacted]")));
        }

        // 6. Clean cancellation via stop()
        {
            holdConnection = true;
            const int beforeCount = receivedCount;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({{"question", "Cancel me"}, {"provider", "openai-api"}});
            QVERIFY(backend.busy());
            QTRY_COMPARE_WITH_TIMEOUT(receivedCount, beforeCount + 1, 5000);
            backend.stop();
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 5000);
            QVERIFY(!backend.busy());
            QVERIFY(!backend.succeeded());
            QCOMPARE(backend.answer(), QStringLiteral("Stopped."));
            holdConnection = false;
        }
    }
};

QTEST_GUILESS_MAIN(MultiProviderTests)
#include "multi_provider_tests.moc"
