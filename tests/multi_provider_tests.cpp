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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStringList>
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
        "prompt = sys.stdin.read()\n"
        "argv = sys.argv[1:]\n"
        "with open(LOG_PATH, 'a', encoding='utf-8') as f:\n"
        "    f.write(json.dumps({'bin': 'agy', 'argv': argv, 'leaked': leaked}) + '\\n')\n"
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
        "out = {\n"
        "    'conversation_id': 'conv-agy-1',\n"
        "    'status': 'OK',\n"
        "    'response': json.dumps(payload),\n"
        "    'error': '',\n"
        "    'usage': {'input_tokens': 160, 'output_tokens': 65, 'thinking_tokens': 20, 'cache_read_tokens': 40, 'total_tokens': 225}\n"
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
                QVERIFY(argv.contains(QStringLiteral("--json-schema")));
                QVERIFY(argv.contains(QStringLiteral("--disable-slash-commands")));
                QVERIFY(argv.contains(QStringLiteral("--sandbox")));
                QVERIFY(argv.contains(QStringLiteral("-p")));
                QVERIFY(argv.contains(QStringLiteral("-")));
                if (argv.contains(QStringLiteral("gemini-4-neon-medium")) && argv.contains(QStringLiteral("high")))
                    sawAgyFlags = true;
            }
        }
        QVERIFY(sawClaudeWebSearch);
        QVERIFY(sawClaudeToolsDisabled);
        QVERIFY(sawGeminiModel);
        QVERIFY(sawAgyFlags);

        // Verify Antigravity error envelope (even with exit code 0) reports the error cleanly.
        const AgentProvider::ParsedReply agyErr = AgentProvider::parseStdoutReply(
            QStringLiteral("antigravity"),
            QByteArrayLiteral("AGY_ERROR: {\"status\":\"DEADLINE_EXCEEDED\"}\n"
                              "{\"status\":\"ERROR\",\"response\":\"\",\"error\":\"Quota exceeded\",\"usage\":{\"input_tokens\":10,\"cache_read_tokens\":2,\"output_tokens\":0}}\n"));
        QVERIFY(!agyErr.ok);
        QCOMPARE(agyErr.error, QStringLiteral("Quota exceeded"));
        QCOMPARE(agyErr.usage.value(QStringLiteral("cached_input_tokens")).toInteger(), 2);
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
};

QTEST_GUILESS_MAIN(MultiProviderTests)
#include "multi_provider_tests.moc"
