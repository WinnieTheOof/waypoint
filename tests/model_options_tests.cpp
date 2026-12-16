#include "backend.h"
#include "codexcatalog.h"
#include "modelprefs.h"
#include "researchgroup.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1Char>
#include <QObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

namespace {

bool writeExecutable(const QString &path, const QByteArray &contents) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (file.write(contents) != contents.size())
        return false;
    file.close();
    return QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

QStringList readJsonStringList(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const auto array = QJsonDocument::fromJson(file.readAll()).array();
    QStringList values;
    values.reserve(array.size());
    for (const auto &entry : array)
        values.append(entry.toString());
    return values;
}

bool hasFlagValue(const QStringList &args, const QString &flag, const QString &value) {
    for (qsizetype i = 0; i + 1 < args.size(); ++i) {
        if (args.at(i) == flag && args.at(i + 1) == value)
            return true;
    }
    return false;
}

bool containsEffortArg(const QStringList &args) {
    for (const auto &arg : args) {
        if (arg.startsWith(QStringLiteral("model_reasoning_effort=")))
            return true;
    }
    return false;
}

} // namespace

class ModelOptionsTests : public QObject {
    Q_OBJECT

private slots:
    void normalizesModelOptions() {
        QVERIFY(normalizeModelOptions({}).isEmpty());

        const auto valid = normalizeModelOptions({
            {"model", "gpt-5.4-codex:latest/v1_0"},
            {"effort", "xhigh"},
            {"extra", "ignored"}
        });
        QCOMPARE(valid.size(), qsizetype(2));
        QCOMPARE(valid.value("model").toString(), QStringLiteral("gpt-5.4-codex:latest/v1_0"));
        QCOMPARE(valid.value("effort").toString(), QStringLiteral("xhigh"));
        QVERIFY(!valid.contains("extra"));

        const auto onlyModel = normalizeModelOptions({{"model", "o3-mini"}});
        QCOMPARE(onlyModel.size(), qsizetype(1));
        QCOMPARE(onlyModel.value("model").toString(), QStringLiteral("o3-mini"));

        const auto onlyEffort = normalizeModelOptions({{"effort", "low_1-a"}});
        QCOMPARE(onlyEffort.size(), qsizetype(1));
        QCOMPARE(onlyEffort.value("effort").toString(), QStringLiteral("low_1-a"));

        // Reject flag-injection, whitespace, uppercase efforts, quotes, and oversized values.
        const QStringList badModels{
            QStringLiteral(""),
            QStringLiteral("-gpt-5"),
            QStringLiteral("--sandbox"),
            QStringLiteral(".hidden"),
            QStringLiteral("gpt 5"),
            QStringLiteral("gpt-5\"evil"),
            QStringLiteral("gpt-5\nnext"),
            QString(121, QLatin1Char('a'))
        };
        for (const auto &bad : badModels)
            QVERIFY2(!normalizeModelOptions({{"model", bad}}).contains("model"), qPrintable(bad));

        const QStringList badEfforts{
            QStringLiteral(""),
            QStringLiteral("High"),
            QStringLiteral("1high"),
            QStringLiteral("-high"),
            QStringLiteral("high\"evil"),
            QStringLiteral("high level"),
            QString(25, QLatin1Char('a'))
        };
        for (const auto &bad : badEfforts)
            QVERIFY2(!normalizeModelOptions({{"effort", bad}}).contains("effort"), qPrintable(bad));
    }

    void catalogListsPaginatedModelsAndResolvesSelections() {
        QTemporaryDir tools;
        QVERIFY(tools.isValid());
        const auto fakeCodex = tools.filePath(QStringLiteral("codex"));
        QVERIFY(writeExecutable(fakeCodex,
            "#!/usr/bin/env python3\n"
            "import json, os, sys\n"
            "\n"
            "assert sys.argv[1:4] == ['app-server', '--listen', 'stdio://']\n"
            "assert 'OPENAI_API_KEY' not in os.environ\n"
            "assert 'CODEX_API_KEY' not in os.environ\n"
            "\n"
            "for raw in sys.stdin:\n"
            "    line = raw.strip()\n"
            "    if not line:\n"
            "        continue\n"
            "    msg = json.loads(line)\n"
            "    method = msg.get('method')\n"
            "    req_id = msg.get('id')\n"
            "    if method == 'initialize':\n"
            "        print(json.dumps({'id': req_id, 'result': {'serverInfo': {'name': 'fake'}}}), flush=True)\n"
            "    elif method == 'initialized':\n"
            "        continue\n"
            "    elif method == 'model/list':\n"
            "        cursor = (msg.get('params') or {}).get('cursor')\n"
            "        if not cursor:\n"
            "            print(json.dumps({\n"
            "                'id': req_id,\n"
            "                'result': {\n"
            "                    'data': [\n"
            "                        {\n"
            "                            'model': 'gpt-5',\n"
            "                            'displayName': 'GPT-5',\n"
            "                            'isDefault': True,\n"
            "                            'supportedReasoningEfforts': [\n"
            "                                {'reasoningEffort': 'low', 'description': 'Fast responses'},\n"
            "                                {'reasoningEffort': 'high', 'description': 'Deep reasoning'},\n"
            "                                {'reasoningEffort': 'INVALID!', 'description': 'Must be ignored'}\n"
            "                            ]\n"
            "                        },\n"
            "                        {\n"
            "                            'model': 'internal-hidden',\n"
            "                            'displayName': 'Hidden',\n"
            "                            'hidden': True\n"
            "                        },\n"
            "                        {\n"
            "                            'model': '--bad-model',\n"
            "                            'displayName': 'Bad'\n"
            "                        }\n"
            "                    ],\n"
            "                    'nextCursor': 'page-2'\n"
            "                }\n"
            "            }), flush=True)\n"
            "        elif cursor == 'page-2':\n"
            "            print(json.dumps({\n"
            "                'id': req_id,\n"
            "                'result': {\n"
            "                    'data': [\n"
            "                        {\n"
            "                            'model': 'gpt-5',\n"
            "                            'displayName': 'Duplicate GPT-5'\n"
            "                        },\n"
            "                        {\n"
            "                            'model': 'o3-mini',\n"
            "                            'displayName': '',\n"
            "                            'isDefault': False,\n"
            "                            'supportedReasoningEfforts': [\n"
            "                                {'reasoningEffort': 'medium', 'description': 'Balanced'}\n"
            "                            ]\n"
            "                        },\n"
            "                        {\n"
            "                            'id': 'gpt-4.1',\n"
            "                            'displayName': 'GPT-4.1',\n"
            "                            'supportedReasoningEfforts': []\n"
            "                        }\n"
            "                    ]\n"
            "                }\n"
            "            }), flush=True)\n"));

        const auto originalPath = qgetenv("PATH");
        const auto originalOpenAi = qgetenv("OPENAI_API_KEY");
        const auto originalCodexKey = qgetenv("CODEX_API_KEY");
        const auto restoreEnv = qScopeGuard([&] {
            qputenv("PATH", originalPath);
            if (originalOpenAi.isNull())
                qunsetenv("OPENAI_API_KEY");
            else
                qputenv("OPENAI_API_KEY", originalOpenAi);
            if (originalCodexKey.isNull())
                qunsetenv("CODEX_API_KEY");
            else
                qputenv("CODEX_API_KEY", originalCodexKey);
        });
        qputenv("PATH", tools.path().toUtf8() + ":" + originalPath);
        qputenv("OPENAI_API_KEY", "should-be-removed");
        qputenv("CODEX_API_KEY", "should-be-removed");

        CodexCatalog catalog;
        // Before loading catalog: empty selection is valid; specific selection is kept unverified.
        const auto preDefault = catalog.resolveSelection({});
        QCOMPARE(preDefault.value("model").toString(), QString());
        QCOMPARE(preDefault.value("effort").toString(), QString());
        QCOMPARE(preDefault.value("modelLabel").toString(), QStringLiteral("Codex default"));
        QCOMPARE(preDefault.value("effortLabel").toString(), QStringLiteral("Default"));
        QVERIFY(preDefault.value("valid").toBool());

        const auto preSaved = catalog.resolveSelection({{"model", "gpt-5"}, {"effort", "high"}});
        QCOMPARE(preSaved.value("model").toString(), QStringLiteral("gpt-5"));
        QCOMPARE(preSaved.value("effort").toString(), QStringLiteral("high"));
        QCOMPARE(preSaved.value("modelLabel").toString(), QStringLiteral("gpt-5"));
        QCOMPARE(preSaved.value("effortLabel").toString(), QStringLiteral("High"));
        QVERIFY(!preSaved.value("valid").toBool());

        catalog.refresh();
        QTRY_VERIFY(!catalog.busy() && catalog.models().size() == 3);
        QCOMPARE(catalog.notice(), QString());
        QCOMPARE(catalog.defaultModelId(), QStringLiteral("gpt-5"));
        QCOMPARE(catalog.modelInfo(QStringLiteral("gpt-5")).value("label").toString(), QStringLiteral("GPT-5"));
        QCOMPARE(catalog.modelInfo(QStringLiteral("o3-mini")).value("label").toString(), QStringLiteral("o3-mini"));
        QCOMPARE(catalog.modelInfo(QStringLiteral("gpt-4.1")).value("label").toString(), QStringLiteral("GPT-4.1"));
        QVERIFY(catalog.modelInfo(QStringLiteral("internal-hidden")).isEmpty());
        QVERIFY(catalog.modelInfo(QStringLiteral("--bad-model")).isEmpty());

        QCOMPARE(catalog.effortsForModel(QStringLiteral("gpt-5")).size(), qsizetype(2));
        QCOMPARE(catalog.effortsForModel(QString()).size(), qsizetype(2));
        QCOMPARE(catalog.effortsForModel(QStringLiteral("o3-mini")).size(), qsizetype(1));
        QVERIFY(catalog.effortsForModel(QStringLiteral("gpt-4.1")).isEmpty());
        QVERIFY(catalog.effortsForModel(QStringLiteral("unknown-model")).isEmpty());

        const auto exact = catalog.resolveSelection({{"model", "gpt-5"}, {"effort", "high"}});
        QVERIFY(exact.value("valid").toBool());
        QCOMPARE(exact.value("model").toString(), QStringLiteral("gpt-5"));
        QCOMPARE(exact.value("effort").toString(), QStringLiteral("high"));
        QCOMPARE(exact.value("modelLabel").toString(), QStringLiteral("GPT-5"));
        QCOMPARE(exact.value("effortLabel").toString(), QStringLiteral("High"));

        const auto defaultWithEffort = catalog.resolveSelection({{"effort", "low"}});
        QVERIFY(defaultWithEffort.value("valid").toBool());
        QCOMPARE(defaultWithEffort.value("model").toString(), QString());
        QCOMPARE(defaultWithEffort.value("effort").toString(), QStringLiteral("low"));
        QCOMPARE(defaultWithEffort.value("modelLabel").toString(), QStringLiteral("Codex default"));
        QCOMPARE(defaultWithEffort.value("effortLabel").toString(), QStringLiteral("Low"));

        const auto unsupportedEffort = catalog.resolveSelection({{"model", "o3-mini"}, {"effort", "high"}});
        QVERIFY(!unsupportedEffort.value("valid").toBool());
        QCOMPARE(unsupportedEffort.value("model").toString(), QStringLiteral("o3-mini"));
        QCOMPARE(unsupportedEffort.value("effort").toString(), QString());
        QCOMPARE(unsupportedEffort.value("modelLabel").toString(), QStringLiteral("o3-mini"));
        QCOMPARE(unsupportedEffort.value("effortLabel").toString(), QStringLiteral("Default"));

        const auto missingModel = catalog.resolveSelection({{"model", "retired-model"}, {"effort", "low"}});
        QVERIFY(!missingModel.value("valid").toBool());
        QCOMPARE(missingModel.value("model").toString(), QString());
        QCOMPARE(missingModel.value("effort").toString(), QString());
        QCOMPARE(missingModel.value("modelLabel").toString(), QStringLiteral("Codex default"));
        QCOMPARE(missingModel.value("effortLabel").toString(), QStringLiteral("Default"));

        const auto malformedInput = catalog.resolveSelection({{"model", "--bad"}, {"effort", "low"}});
        QVERIFY(!malformedInput.value("valid").toBool());
        QCOMPARE(malformedInput.value("model").toString(), QString());
        QCOMPARE(malformedInput.value("effort").toString(), QStringLiteral("low"));
    }

    void catalogHandlesErrorsAndTimeout() {
        QTemporaryDir tools;
        QVERIFY(tools.isValid());
        const auto fakeCodex = tools.filePath(QStringLiteral("codex"));
        QVERIFY(writeExecutable(fakeCodex,
            "#!/usr/bin/env python3\n"
            "import json, os, sys, time\n"
            "\n"
            "mode = os.environ.get('WAYPOINT_CATALOG_MODE', 'error')\n"
            "for raw in sys.stdin:\n"
            "    line = raw.strip()\n"
            "    if not line:\n"
            "        continue\n"
            "    msg = json.loads(line)\n"
            "    method = msg.get('method')\n"
            "    req_id = msg.get('id')\n"
            "    if method == 'initialize':\n"
            "        print(json.dumps({'id': req_id, 'result': {}}), flush=True)\n"
            "    elif method == 'initialized':\n"
            "        continue\n"
            "    elif method == 'model/list':\n"
            "        if mode == 'error':\n"
            "            print(json.dumps({'id': req_id, 'error': {'code': -32000, 'message': 'boom'}}), flush=True)\n"
            "        elif mode == 'loop':\n"
            "            print(json.dumps({'id': req_id, 'result': {'data': [], 'nextCursor': 'repeat'}}), flush=True)\n"
            "        elif mode == 'empty':\n"
            "            print(json.dumps({'id': req_id, 'result': {'data': []}}), flush=True)\n"
            "        elif mode == 'timeout':\n"
            "            time.sleep(10)\n"));

        const auto originalPath = qgetenv("PATH");
        const auto restoreEnv = qScopeGuard([&] {
            qputenv("PATH", originalPath);
            qunsetenv("WAYPOINT_CATALOG_MODE");
        });
        qputenv("PATH", tools.path().toUtf8() + ":" + originalPath);

        // JSON-RPC error response
        qputenv("WAYPOINT_CATALOG_MODE", "error");
        {
            CodexCatalog catalog;
            catalog.refresh();
            QTRY_VERIFY(!catalog.busy() && !catalog.notice().isEmpty());
            QVERIFY(catalog.models().isEmpty());
            QCOMPARE(catalog.notice(), QStringLiteral("Codex could not list available models."));
        }

        // Repeating cursor loop protection
        qputenv("WAYPOINT_CATALOG_MODE", "loop");
        {
            CodexCatalog catalog;
            catalog.refresh();
            QTRY_VERIFY(!catalog.busy() && !catalog.notice().isEmpty());
            QCOMPARE(catalog.notice(), QStringLiteral("The Codex model list could not be completed."));
        }

        // Empty model list notice
        qputenv("WAYPOINT_CATALOG_MODE", "empty");
        {
            CodexCatalog catalog;
            catalog.refresh();
            QTRY_VERIFY(!catalog.busy() && !catalog.notice().isEmpty());
            QCOMPARE(catalog.notice(), QStringLiteral("Codex reported no selectable models."));
        }

        // Timeout handling
        qputenv("WAYPOINT_CATALOG_MODE", "timeout");
        {
            CodexCatalog catalog;
            catalog.setTimeoutMs(200);
            catalog.refresh();
            QTRY_VERIFY_WITH_TIMEOUT(!catalog.busy() && !catalog.notice().isEmpty(), 5000);
            QCOMPARE(catalog.notice(), QStringLiteral("Codex took too long to list models."));
        }
    }

    void backendPassesNormalizedModelAndEffortArguments() {
        QTemporaryDir tools;
        QVERIFY(tools.isValid());
        const auto fakeCodex = tools.filePath(QStringLiteral("codex"));
        const auto argsFile = tools.filePath(QStringLiteral("argv.json"));
        QVERIFY(writeExecutable(fakeCodex,
            "#!/usr/bin/env python3\n"
            "import json, os, sys\n"
            "from pathlib import Path\n"
            "\n"
            "Path(os.environ['WAYPOINT_ARGV_FILE']).write_text(json.dumps(sys.argv[1:]))\n"
            "sys.stdin.read()\n"
            "output = Path(sys.argv[sys.argv.index('--output-last-message') + 1])\n"
            "output.write_text(json.dumps({'answer': 'ok'}))\n"));

        const auto originalPath = qgetenv("PATH");
        const auto restoreEnv = qScopeGuard([&] {
            qputenv("PATH", originalPath);
            qunsetenv("WAYPOINT_ARGV_FILE");
        });
        qputenv("PATH", tools.path().toUtf8() + ":" + originalPath);
        qputenv("WAYPOINT_ARGV_FILE", argsFile.toUtf8());

        Backend backend;

        // 1. Default request without model/effort
        QFile::remove(argsFile);
        backend.askWithContext({{"question", "Default call"}});
        QTRY_VERIFY(!backend.busy() && backend.succeeded());
        auto args = readJsonStringList(argsFile);
        QVERIFY(!args.isEmpty());
        QCOMPARE(args.constLast(), QStringLiteral("-"));
        QVERIFY(!args.contains(QStringLiteral("--model")));
        QVERIFY(!containsEffortArg(args));

        // 2. Both valid model and effort
        QFile::remove(argsFile);
        backend.askWithContext({
            {"question", "Configured call"},
            {"model", "gpt-5.4"},
            {"effort", "high"}
        });
        QTRY_VERIFY(!backend.busy() && backend.succeeded());
        args = readJsonStringList(argsFile);
        QCOMPARE(args.constLast(), QStringLiteral("-"));
        QVERIFY(hasFlagValue(args, QStringLiteral("--model"), QStringLiteral("gpt-5.4")));
        QVERIFY(hasFlagValue(args, QStringLiteral("-c"), QStringLiteral("model_reasoning_effort=\"high\"")));
        QVERIFY(args.indexOf(QStringLiteral("--model")) < args.size() - 1);

        // 3. Malformed model and effort are dropped safely
        QFile::remove(argsFile);
        backend.askWithContext({
            {"question", "Invalid options"},
            {"model", "--dangerously-bypass"},
            {"effort", "HIGH;bad"}
        });
        QTRY_VERIFY(!backend.busy() && backend.succeeded());
        args = readJsonStringList(argsFile);
        QVERIFY(!args.contains(QStringLiteral("--model")));
        QVERIFY(!containsEffortArg(args));

        // 4. Model only
        QFile::remove(argsFile);
        backend.askWithContext({{"question", "Model only"}, {"model", "o3-mini"}});
        QTRY_VERIFY(!backend.busy() && backend.succeeded());
        args = readJsonStringList(argsFile);
        QVERIFY(hasFlagValue(args, QStringLiteral("--model"), QStringLiteral("o3-mini")));
        QVERIFY(!containsEffortArg(args));

        // 5. Effort only
        QFile::remove(argsFile);
        backend.askWithContext({{"question", "Effort only"}, {"effort", "low"}});
        QTRY_VERIFY(!backend.busy() && backend.succeeded());
        args = readJsonStringList(argsFile);
        QVERIFY(!args.contains(QStringLiteral("--model")));
        QVERIFY(hasFlagValue(args, QStringLiteral("-c"), QStringLiteral("model_reasoning_effort=\"low\"")));
    }

    void researchGroupForwardsModelOptionsToBothWorkers() {
        QTemporaryDir tools;
        QVERIFY(tools.isValid());
        const auto fakeCodex = tools.filePath(QStringLiteral("codex"));
        const auto run1Dir = tools.filePath(QStringLiteral("run1"));
        const auto run2Dir = tools.filePath(QStringLiteral("run2"));
        QVERIFY(QDir().mkpath(run1Dir));
        QVERIFY(QDir().mkpath(run2Dir));
        QVERIFY(writeExecutable(fakeCodex,
            "#!/usr/bin/env python3\n"
            "import json, os, sys, uuid\n"
            "from pathlib import Path\n"
            "\n"
            "log_dir = Path(os.environ['WAYPOINT_ARGV_DIR'])\n"
            "(log_dir / f'{os.getpid()}_{uuid.uuid4().hex}.json').write_text(json.dumps(sys.argv[1:]))\n"
            "sys.stdin.read()\n"
            "output = Path(sys.argv[sys.argv.index('--output-last-message') + 1])\n"
            "output.write_text(json.dumps({'answer': 'Verified research evidence.'}))\n"));

        const auto originalPath = qgetenv("PATH");
        const auto restoreEnv = qScopeGuard([&] {
            qputenv("PATH", originalPath);
            qunsetenv("WAYPOINT_ARGV_DIR");
        });
        qputenv("PATH", tools.path().toUtf8() + ":" + originalPath);

        ResearchGroup group;
        QSignalSpy readySpy(&group, &ResearchGroup::ready);

        // Run 1: explicit model and effort forwarded to both workers
        qputenv("WAYPOINT_ARGV_DIR", run1Dir.toUtf8());
        group.start(QStringLiteral("Compare benchmarks"), QString(), QString(), QStringLiteral("chat-1"),
                    {{"model", "gpt-5.4"}, {"effort", "xhigh"}});
        QTRY_COMPARE(readySpy.size(), 1);
        const auto run1Files = QDir(run1Dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files);
        QCOMPARE(run1Files.size(), qsizetype(2));
        for (const auto &info : run1Files) {
            const auto args = readJsonStringList(info.filePath());
            QVERIFY(hasFlagValue(args, QStringLiteral("--model"), QStringLiteral("gpt-5.4")));
            QVERIFY(hasFlagValue(args, QStringLiteral("-c"), QStringLiteral("model_reasoning_effort=\"xhigh\"")));
            QVERIFY(hasFlagValue(args, QStringLiteral("-c"), QStringLiteral("web_search=\"live\"")));
        }

        // Run 2: backward-compatible call without trailing modelOptions
        qputenv("WAYPOINT_ARGV_DIR", run2Dir.toUtf8());
        group.start(QStringLiteral("Compare defaults"));
        QTRY_COMPARE(readySpy.size(), 2);
        const auto run2Files = QDir(run2Dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files);
        QCOMPARE(run2Files.size(), qsizetype(2));
        for (const auto &info : run2Files) {
            const auto args = readJsonStringList(info.filePath());
            QVERIFY(!args.contains(QStringLiteral("--model")));
            QVERIFY(!containsEffortArg(args));
        }
    }

    void modelPrefsPersistsProfileAndChatOverridesAndRespectsPrivateMode() {
        QTemporaryDir profileDir;
        QVERIFY(profileDir.isValid());

        {
            ModelPrefs prefs(profileDir.path(), false);
            QSignalSpy changedSpy(&prefs, &ModelPrefs::changed);

            QCOMPARE(prefs.defaults().value("model").toString(), QString());
            QCOMPARE(prefs.defaults().value("effort").toString(), QString());
            QVERIFY(prefs.chatOptions(QStringLiteral("chat-1")).isEmpty());
            QVERIFY(!prefs.hasChatOptions(QStringLiteral("chat-1")));

            QVERIFY(prefs.saveDefaults({{"model", "gpt-5"}, {"effort", "medium"}}));
            QCOMPARE(changedSpy.size(), 1);
            QCOMPARE(prefs.defaults().value("model").toString(), QStringLiteral("gpt-5"));
            QCOMPARE(prefs.defaults().value("effort").toString(), QStringLiteral("medium"));
            QVERIFY(QFile::exists(profileDir.filePath(QStringLiteral("models.ini"))));

            const auto inherited = prefs.effectiveOptions(QStringLiteral("chat-1"));
            QCOMPARE(inherited.value("model").toString(), QStringLiteral("gpt-5"));
            QCOMPARE(inherited.value("effort").toString(), QStringLiteral("medium"));

            // Partial chat override merges over profile default
            QVERIFY(prefs.saveChatOptions(QStringLiteral("chat-1"), {{"effort", "high"}}));
            QVERIFY(prefs.hasChatOptions(QStringLiteral("chat-1")));
            QCOMPARE(prefs.chatOptions(QStringLiteral("chat-1")).value("effort").toString(), QStringLiteral("high"));
            QVERIFY(!prefs.chatOptions(QStringLiteral("chat-1")).contains("model"));
            const auto merged = prefs.effectiveOptions(QStringLiteral("chat-1"));
            QCOMPARE(merged.value("model").toString(), QStringLiteral("gpt-5"));
            QCOMPARE(merged.value("effort").toString(), QStringLiteral("high"));

            // Full chat override on another chat stays isolated
            QVERIFY(prefs.saveChatOptions(QStringLiteral("chat-2"), {{"model", "o3-mini"}, {"effort", "low"}}));
            const auto chat2 = prefs.effectiveOptions(QStringLiteral("chat-2"));
            QCOMPARE(chat2.value("model").toString(), QStringLiteral("o3-mini"));
            QCOMPARE(chat2.value("effort").toString(), QStringLiteral("low"));

            // Invalid chat IDs are rejected
            QVERIFY(!prefs.saveChatOptions(QString(), {{"model", "gpt-5"}}));
            QVERIFY(!prefs.saveChatOptions(QStringLiteral("../escape"), {{"model", "gpt-5"}}));
            QVERIFY(!prefs.clearChatOptions(QString()));
            QVERIFY(prefs.chatOptions(QStringLiteral("../escape")).isEmpty());
        }

        // Reload from disk in a fresh instance
        {
            ModelPrefs restored(profileDir.path(), false);
            QCOMPARE(restored.defaults().value("model").toString(), QStringLiteral("gpt-5"));
            QCOMPARE(restored.defaults().value("effort").toString(), QStringLiteral("medium"));
            QCOMPARE(restored.effectiveOptions(QStringLiteral("chat-1")).value("model").toString(),
                     QStringLiteral("gpt-5"));
            QCOMPARE(restored.effectiveOptions(QStringLiteral("chat-1")).value("effort").toString(),
                     QStringLiteral("high"));
            QCOMPARE(restored.effectiveOptions(QStringLiteral("chat-2")).value("model").toString(),
                     QStringLiteral("o3-mini"));
            QCOMPARE(restored.effectiveOptions(QStringLiteral("chat-2")).value("effort").toString(),
                     QStringLiteral("low"));

            QVERIFY(restored.clearChatOptions(QStringLiteral("chat-1")));
            QVERIFY(!restored.hasChatOptions(QStringLiteral("chat-1")));
            QCOMPARE(restored.effectiveOptions(QStringLiteral("chat-1")).value("effort").toString(),
                     QStringLiteral("medium"));

            // Invalid values are sanitized out
            QVERIFY(restored.saveDefaults({{"model", "--bad"}, {"effort", "BAD"}}));
            QCOMPARE(restored.defaults().value("model").toString(), QString());
            QCOMPARE(restored.defaults().value("effort").toString(), QString());
        }

        // Private mode keeps choices in memory and never writes to disk
        QTemporaryDir privateDir;
        QVERIFY(privateDir.isValid());
        ModelPrefs privatePrefs(privateDir.path(), true);
        QVERIFY(privatePrefs.isPrivateMode());
        QVERIFY(privatePrefs.saveDefaults({{"model", "gpt-5.4"}, {"effort", "low"}}));
        QVERIFY(privatePrefs.saveChatOptions(QStringLiteral("private-chat"), {{"effort", "high"}}));
        QCOMPARE(privatePrefs.effectiveOptions(QStringLiteral("private-chat")).value("model").toString(),
                 QStringLiteral("gpt-5.4"));
        QCOMPARE(privatePrefs.effectiveOptions(QStringLiteral("private-chat")).value("effort").toString(),
                 QStringLiteral("high"));
        QVERIFY(privatePrefs.clearChatOptions(QStringLiteral("private-chat")));
        QCOMPARE(privatePrefs.effectiveOptions(QStringLiteral("private-chat")).value("effort").toString(),
                 QStringLiteral("low"));
        QVERIFY(!QFile::exists(privateDir.filePath(QStringLiteral("models.ini"))));
    }
};

QTEST_GUILESS_MAIN(ModelOptionsTests)
#include "model_options_tests.moc"
