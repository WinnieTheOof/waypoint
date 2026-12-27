#include "backend.h"
#include "taskscratchpad.h"
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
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

QByteArray fakeOperateCodexScript() {
    return QByteArray(
        "#!/usr/bin/env python3\n"
        "import json, sys\n"
        "prompt = sys.stdin.read()\n"
        "argv = sys.argv[1:]\n"
        "out_file = argv[argv.index('--output-last-message') + 1]\n"
        "if 'STEP_DONE' in prompt:\n"
        "    assert 'concise completion note' in prompt and 'discrepancies' in prompt\n"
        "if 'STEP_BATCH' in prompt:\n"
        "    actions = [dict(kind=k, target=i+1, value='abc') for i,k in enumerate(['type','click','type','type'])]\n"
        "    reply = dict(answer='Fill form', action=actions[0], next_actions=actions[1:])\n"
        "elif 'STEP_MANUAL' in prompt:\n"
        "    reply = {'answer': 'Please sign in to Lenovo Education Store, then click Continue.', 'open_url': '', 'find_text': '', 'action': {'kind': 'manual_step', 'target': 0, 'value': ''}, 'result_table': None}\n"
        "elif 'STEP_SAVE_ITEM' in prompt:\n"
        "    payload = json.dumps({'title': 'ThinkPad X1 Carbon', 'category': 'deal', 'url': 'https://lenovo.example/x1', 'fields': {'price': '1299 EUR', 'ram': '32GB'}})\n"
        "    reply = {'answer': 'Saved deal.', 'open_url': '', 'find_text': '', 'action': {'kind': 'save_item', 'target': 0, 'value': payload}, 'result_table': None}\n"
        "elif 'STEP_PRESS_KEY' in prompt:\n"
        "    reply = {'answer': 'Submitting search.', 'open_url': '', 'find_text': '', 'action': {'kind': 'press_key', 'target': 1, 'value': 'Enter'}, 'result_table': None}\n"
        "elif 'STEP_GO_BACK' in prompt:\n"
        "    reply = {'answer': 'Returning to deals list.', 'open_url': '', 'find_text': '', 'action': {'kind': 'go_back', 'target': 0, 'value': ''}, 'result_table': None}\n"
        "elif 'STEP_MCP_CALL' in prompt:\n"
        "    assert 'mcp_tools' in prompt and 'lookup_deal' in prompt\n"
        "    payload = json.dumps({'serverId': 'srv-1', 'tool': 'lookup_deal', 'arguments': {'sku': 'X1'}})\n"
        "    reply = {'answer': 'Querying deal price via MCP.', 'open_url': '', 'find_text': '', 'action': {'kind': 'mcp_call', 'target': 0, 'value': payload}, 'result_table': None}\n"
        "else:\n"
        "    reply = {'answer': 'Best deals compared.', 'open_url': '', 'find_text': '', 'action': {'kind': 'done', 'target': 0, 'value': ''}, 'result_table': {'title': 'Lenovo Deals', 'columns': ['Model', 'Price'], 'rows': [{'cells': ['ThinkPad X1', '1299'], 'url': 'https://lenovo.example/x1'}]}}\n"
        "with open(out_file, 'w', encoding='utf-8') as f:\n"
        "    json.dump(reply, f)\n"
        "print(json.dumps({'type': 'turn.completed', 'usage': {'input_tokens': 50, 'cached_input_tokens': 0, 'output_tokens': 20}}))\n");
}

} // namespace

class AgenticWorkflowsTests : public QObject {
    Q_OBJECT

private slots:
    void scratchpadDealsDeduplicationResultTablePersistenceAndReset() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        TaskScratchpad pad(dir.path(), false);
        QSignalSpy changedSpy(&pad, &TaskScratchpad::changed);

        const QVariantMap r1 = pad.addItemFromJson(QStringLiteral("chat-deals"), QStringLiteral(
            "{\"title\":\"ThinkPad X1 Carbon Gen 12\",\"category\":\"deal\","
            "\"url\":\"https://lenovo.example/edu/x1\",\"fields\":{\"price\":\"1399 EUR\",\"ram\":\"16GB\",\"cpu\":\"Core Ultra 7\"}}"));
        QVERIFY(r1.value(QStringLiteral("ok")).toBool());
        QCOMPARE(r1.value(QStringLiteral("updated")).toBool(), false);
        QCOMPARE(pad.itemCount(QStringLiteral("chat-deals")), 1);

        // Updating the same title + URL merges fields without duplicating the row.
        const QVariantMap r2 = pad.addItemFromJson(QStringLiteral("chat-deals"), QStringLiteral(
            "{\"title\":\"ThinkPad X1 Carbon Gen 12\",\"category\":\"deal\","
            "\"url\":\"https://lenovo.example/edu/x1\",\"fields\":{\"price\":\"1299 EUR\",\"ram\":\"32GB\",\"storage\":\"1TB SSD\"}}"));
        QVERIFY(r2.value(QStringLiteral("ok")).toBool());
        QCOMPARE(r2.value(QStringLiteral("updated")).toBool(), true);
        QCOMPARE(pad.itemCount(QStringLiteral("chat-deals")), 1);

        // Unsafe URL schemes are stripped safely.
        const QVariantMap r3 = pad.addOrUpdateItem(QStringLiteral("chat-deals"), {
            {QStringLiteral("title"), QStringLiteral("ThinkPad T14s Gen 6")},
            {QStringLiteral("category"), QStringLiteral("deal")},
            {QStringLiteral("url"), QStringLiteral("javascript:alert(1)")},
            {QStringLiteral("fields"), QVariantMap{{QStringLiteral("price"), QStringLiteral("1149 EUR")},
                                                   {QStringLiteral("ram"), QStringLiteral("32GB")}}}
        });
        QVERIFY(r3.value(QStringLiteral("ok")).toBool());
        QCOMPARE(pad.itemCount(QStringLiteral("chat-deals")), 2);

        const QVariantList items = pad.itemsForChat(QStringLiteral("chat-deals"));
        QCOMPARE(items.at(0).toMap().value(QStringLiteral("fields")).toMap().value(QStringLiteral("price")).toString(),
                 QStringLiteral("1299 EUR"));
        QCOMPARE(items.at(0).toMap().value(QStringLiteral("fields")).toMap().value(QStringLiteral("cpu")).toString(),
                 QStringLiteral("Core Ultra 7"));
        QVERIFY(items.at(1).toMap().value(QStringLiteral("url")).toString().isEmpty());

        // ResultTable conversion builds a normalized comparison table.
        const QVariantMap table = pad.toResultTable(QStringLiteral("chat-deals"), QStringLiteral("Education Deals"));
        QCOMPARE(table.value(QStringLiteral("title")).toString(), QStringLiteral("Education Deals"));
        QCOMPARE(table.value(QStringLiteral("rows")).toList().size(), 2);
        QVERIFY(table.value(QStringLiteral("columns")).toList().size() >= 3);

        // Persistence across reload.
        TaskScratchpad reloaded(dir.path(), false);
        QCOMPARE(reloaded.itemCount(QStringLiteral("chat-deals")), 2);
        QCOMPARE(reloaded.contextPayload(QStringLiteral("chat-deals")).size(), 2);

        // Private mode keeps items strictly in memory.
        QTemporaryDir privDir;
        QVERIFY(privDir.isValid());
        TaskScratchpad privPad(privDir.path(), true);
        QVERIFY(privPad.addOrUpdateItem(QStringLiteral("p1"), {{QStringLiteral("title"), QStringLiteral("Private Deal")}})
                    .value(QStringLiteral("ok")).toBool());
        QVERIFY(!QFileInfo::exists(privDir.filePath(QStringLiteral("scratchpad.ini"))));

        // Reset removes persisted scratchpad and clears live state.
        reloaded.reset();
        QCOMPARE(reloaded.itemCount(QStringLiteral("chat-deals")), 0);
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("scratchpad.ini"))));
        QVERIFY(changedSpy.size() >= 3);
    }

    void scratchpadCalendarEventsIcsExportAndGoogleCalendarUrl() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        TaskScratchpad pad(dir.path(), false);
        const QVariantMap e1 = pad.addItemFromJson(QStringLiteral("moodle-chat"), QStringLiteral(
            "{\"title\":\"Algorithms Midterm, Part 1\",\"category\":\"event\","
            "\"url\":\"https://moodle.example/mod/quiz/view.php?id=42\","
            "\"fields\":{\"date\":\"2026-05-14\",\"startTime\":\"09:00\",\"endTime\":\"11:30\","
            "\"course\":\"CS-E4100\",\"location\":\"Hall A; Room 201\",\"description\":\"Closed book, bring ID\"}}"));
        QVERIFY(e1.value(QStringLiteral("ok")).toBool());

        const QVariantMap e2 = pad.addItemFromJson(QStringLiteral("moodle-chat"), QStringLiteral(
            "{\"title\":\"Project Milestone 2\",\"category\":\"event\","
            "\"url\":\"https://moodle.example/mod/assign/view.php?id=99\","
            "\"fields\":{\"date\":\"2026-05-20\",\"course\":\"CS-E4100\"}}"));
        QVERIFY(e2.value(QStringLiteral("ok")).toBool());
        QCOMPARE(pad.eventCount(QStringLiteral("moodle-chat")), 2);

        const QString ics = pad.buildIcs(QStringLiteral("moodle-chat"), QStringLiteral("Moodle Deadlines"));
        QVERIFY(ics.startsWith(QStringLiteral("BEGIN:VCALENDAR\r\n")));
        QVERIFY(ics.contains(QStringLiteral("X-WR-CALNAME:Moodle Deadlines\r\n")));
        QVERIFY(ics.contains(QStringLiteral("DTSTART:20260514T090000\r\n")));
        QVERIFY(ics.contains(QStringLiteral("DTEND:20260514T113000\r\n")));
        QVERIFY(ics.contains(QStringLiteral("SUMMARY:Algorithms Midterm\\, Part 1\r\n")));
        QVERIFY(ics.contains(QStringLiteral("LOCATION:Hall A\\; Room 201\r\n")));
        QVERIFY(ics.contains(QStringLiteral("DTSTART;VALUE=DATE:20260520\r\n")));
        QVERIFY(ics.contains(QStringLiteral("DTEND;VALUE=DATE:20260521\r\n")));
        QVERIFY(ics.endsWith(QStringLiteral("END:VCALENDAR\r\n")));

        const QString outFile = dir.filePath(QStringLiteral("moodle.ics"));
        const QVariantMap exported = pad.exportIcs(QStringLiteral("moodle-chat"), outFile, QStringLiteral("Moodle"));
        QVERIFY(exported.value(QStringLiteral("ok")).toBool());
        QCOMPARE(exported.value(QStringLiteral("eventCount")).toInt(), 2);
        QVERIFY(QFileInfo::exists(outFile));

        // Pre-filled Google Calendar URL for timed event.
        const QVariantMap firstEvent = pad.itemsForChat(QStringLiteral("moodle-chat")).at(0).toMap();
        const QUrl gcalUrl = pad.googleCalendarEventUrl(firstEvent);
        QVERIFY(gcalUrl.isValid());
        QCOMPARE(gcalUrl.host(), QStringLiteral("calendar.google.com"));
        const QUrlQuery q(gcalUrl);
        QCOMPARE(q.queryItemValue(QStringLiteral("action")), QStringLiteral("TEMPLATE"));
        QCOMPARE(q.queryItemValue(QStringLiteral("text"), QUrl::FullyDecoded), QStringLiteral("Algorithms Midterm, Part 1"));
        QCOMPARE(q.queryItemValue(QStringLiteral("dates"), QUrl::FullyDecoded), QStringLiteral("20260514T090000/20260514T113000"));
        QCOMPARE(q.queryItemValue(QStringLiteral("location"), QUrl::FullyDecoded), QStringLiteral("Hall A; Room 201"));
    }

    void workspaceDescriptionsAndPermissionsForNewOperateActions() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace ws(dir.filePath(QStringLiteral("workspace.ini")));

        const QVariantList controls{
            QVariantMap{{QStringLiteral("id"), 1}, {QStringLiteral("kind"), QStringLiteral("type")}, {QStringLiteral("label"), QStringLiteral("Search laptops")}}
        };
        QCOMPARE(ws.pageControlDescription({{QStringLiteral("kind"), QStringLiteral("go_back")}}, controls),
                 QStringLiteral("Go back to the previous page"));
        QCOMPARE(ws.pageControlDescription({{QStringLiteral("kind"), QStringLiteral("press_key")}, {QStringLiteral("target"), 0}, {QStringLiteral("value"), QStringLiteral("Enter")}}, controls),
                 QStringLiteral("Press Enter"));
        QCOMPARE(ws.pageControlDescription({{QStringLiteral("kind"), QStringLiteral("press_key")}, {QStringLiteral("target"), 1}, {QStringLiteral("value"), QStringLiteral("Enter")}}, controls),
                 QStringLiteral("Press Enter on “Search laptops”"));
        // Unsafe keys rejected.
        QVERIFY(ws.pageControlDescription({{QStringLiteral("kind"), QStringLiteral("press_key")}, {QStringLiteral("target"), 0}, {QStringLiteral("value"), QStringLiteral("F12")}}, controls).isEmpty());

        const QVariantMap perms{{QStringLiteral("type"), QStringLiteral("allow")}, {QStringLiteral("navigate"), QStringLiteral("block")}};
        QCOMPARE(ws.browserActionDecision(perms, {{QStringLiteral("kind"), QStringLiteral("save_item")}}, controls), QStringLiteral("allow"));
        QCOMPARE(ws.browserActionDecision(perms, {{QStringLiteral("kind"), QStringLiteral("manual_step")}}, controls), QStringLiteral("ask"));
        QCOMPARE(ws.browserActionDecision(perms, {{QStringLiteral("kind"), QStringLiteral("ask_user")}}, controls), QStringLiteral("ask"));
        QCOMPARE(ws.browserActionDecision(perms, {{QStringLiteral("kind"), QStringLiteral("go_back")}}, controls), QStringLiteral("block"));
        QCOMPARE(ws.browserActionDecision(perms, {{QStringLiteral("kind"), QStringLiteral("press_key")}, {QStringLiteral("value"), QStringLiteral("Enter")}}, controls), QStringLiteral("ask"));
    }

    void autonomousPresetPreservesBlocksAndRequiresReviewForActivation() {
        QTemporaryDir directory;
        Workspace ws(directory.filePath("workspace.ini"));
        auto choices = ws.defaultBrowserPermissions();
        choices["click"] = "block";
        choices["worker_link"] = "ask";
        const auto task = ws.autonomousPermissions(choices, false);
        QCOMPARE(task.value("worker_link").toString(), QString("ask"));
        QCOMPARE(task.value("click").toString(), QString("block"));
        QCOMPARE(task.value("type").toString(), QString("allow"));
        QCOMPARE(ws.autonomousPermissions(choices, true).value("click").toString(), QString("block"));
        QCOMPARE(ws.browserPermissions(), ws.defaultBrowserPermissions());
        const QVariantList controls{
            QVariantMap{{"id", 1}, {"kind", "type"}, {"reviewRequired", false}},
            QVariantMap{{"id", 2}, {"kind", "click"}, {"reviewRequired", false}},
            QVariantMap{{"id", 3}, {"kind", "type"}, {"reviewRequired", true}}
        };
        const auto key = [&](int id, const QString &value) {
            return ws.browserActionDecision(task, {{"kind", "press_key"}, {"target", id}, {"value", value}}, controls);
        };
        QCOMPARE(key(1, "ArrowDown"), QString("allow"));
        QCOMPARE(key(1, "Enter"), QString("ask"));
        QCOMPARE(key(1, "Space"), QString("ask"));
        QCOMPARE(key(2, "Enter"), QString("block"));
        QCOMPARE(key(3, "ArrowDown"), QString("ask"));
        QCOMPARE(key(0, "Enter"), QString("ask"));
        QCOMPARE(ws.browserActionDecision(task, {{"kind", "go_back"}}, {}), QString("ask"));
        QCOMPARE(ws.browserActionDecision(task, {{"kind", "scroll"}}, {}), QString("allow"));
        QCOMPARE(ws.browserOrigin(QUrl("https://store.example:443/a?q=1#test")), QString("https://store.example"));
        QCOMPARE(ws.browserOrigin(QUrl("https://store.example:8443/a")), QString("https://store.example:8443"));
        QVERIFY(ws.browserOrigin(QUrl("file:///tmp/fixture")).isEmpty());
    }

    void workerBatch() {
        QTemporaryDir dir;
        QVERIFY(writeExecutable(dir.filePath("codex"), fakeOperateCodexScript()));
        const auto oldPath = qgetenv("PATH");
        qputenv("PATH", dir.path().toUtf8() + ":" + oldPath);
        const auto restore = qScopeGuard([&] { qputenv("PATH", oldPath); });
        qmlRegisterType<Backend>("Waypoint.Native", 1, 0, "CodexBackend");
        Workspace workspace(dir.filePath("workspace.ini"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("workspace", &workspace);
        QQmlComponent shell(&engine);
        shell.setData(R"(
            import QtQuick
            QtObject {
                property bool privateWindow: true
                property int revision: 1
                property int calls: 0
                property bool loading: false
                property string failure: ''
                property string url: 'https://example.test/'
                property string scenario: ''
                signal visited()
                function tabPage(id) { return this }
                function runJavaScript(script, world, callback) {
                    calls++
                    if (scenario === 'navigation') revision++
                    callback(scenario === 'live' && calls === 2 ? {reviewRequired:true} : {done:true})
                }
            })", QUrl());
        QQmlComponent worker(&engine, QUrl::fromLocalFile(QFINDTESTDATA("../src/BrowseWorker.qml")));
        QVERIFY2(worker.isReady(), qPrintable(worker.errorString()));
        for (const QString scenario : {"allow", "ask", "block", "sensitive", "navigation", "live"}) {
            QScopedPointer<QObject> page(shell.create());
            QVERIFY2(page, qPrintable(shell.errorString()));
            page->setProperty("scenario", scenario);
            QVariantList controls;
            for (int id = 1; id <= 4; ++id)
                controls << QVariantMap{{"id", id}, {"label", "Field"}, {"kind", id == 2 ? "click" : "type"},
                                       {"reviewRequired", id == 2 && scenario == "sensitive"}};
            const auto click = scenario == "ask" || scenario == "block" ? scenario : QString("allow");
            QScopedPointer<QObject> item(worker.createWithInitialProperties({
                {"shell", QVariant::fromValue(page.data())}, {"chatId", "test"}, {"tabId", 1},
                {"modelOptions", QVariantMap{{"provider", "codex"}}},
                {"assignment", QVariantMap{{"objective", "STEP_BATCH"}, {"url", page->property("url")}}},
                {"browserPermissions", QVariantMap{{"type", "allow"}, {"click", click}}},
                {"snapshotRevision", 1}, {"snapshot", QVariantMap{{"controls", controls},
                    {"links", QVariantList{}}, {"page", page->property("url")}, {"actionSnapshot", "fixture"}}}
            }));
            QVERIFY2(item, qPrintable(worker.errorString()));
            auto *model = item->findChild<Backend *>();
            QVERIFY(model);
            QSignalSpy turns(model, &Backend::completed);
            QVERIFY(QMetaObject::invokeMethod(item.data(), "askSnapshot"));
            QVERIFY(turns.wait(5000));
            QCOMPARE(turns.count(), 1);
            QCOMPARE(model->batchedActions().size(), 3);
            QCOMPARE(page->property("calls").toInt(), scenario == "allow" ? 4 : scenario == "live" ? 2 : 1);
            const bool waiting = scenario == "ask" || scenario == "sensitive" || scenario == "live";
            QCOMPARE(item->property("phase").toString(), waiting ? QString("waiting") : QString("loading"));
        }
    }

    void backendOperateActionsAndFinalResultTable() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(binDir));
        QVERIFY(writeExecutable(binDir + QStringLiteral("/codex"), fakeOperateCodexScript()));

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        const auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });

        auto runStep = [](const QString &marker, QJsonObject *outAction, QVariantMap *outTable) {
            Backend backend;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({
                {"question", marker},
                {"operate_tab", true},
                {"result_table", true},
                {"browser_state", QJsonObject{{"page", "https://lenovo.example/edu"}}}
            });
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
            QVERIFY(backend.succeeded());
            *outAction = backend.action();
            *outTable = backend.resultTable();
        };

        QJsonObject action;
        QVariantMap table;

        runStep(QStringLiteral("STEP_MANUAL"), &action, &table);
        QCOMPARE(action.value(QStringLiteral("kind")).toString(), QStringLiteral("manual_step"));

        runStep(QStringLiteral("STEP_SAVE_ITEM"), &action, &table);
        QCOMPARE(action.value(QStringLiteral("kind")).toString(), QStringLiteral("save_item"));
        TaskScratchpad pad(dir.path(), true);
        const QVariantMap saved = pad.addItemFromJson(QStringLiteral("c1"), action.value(QStringLiteral("value")).toString());
        QVERIFY(saved.value(QStringLiteral("ok")).toBool());
        QCOMPARE(saved.value(QStringLiteral("title")).toString(), QStringLiteral("ThinkPad X1 Carbon"));

        runStep(QStringLiteral("STEP_PRESS_KEY"), &action, &table);
        QCOMPARE(action.value(QStringLiteral("kind")).toString(), QStringLiteral("press_key"));
        QCOMPARE(action.value(QStringLiteral("value")).toString(), QStringLiteral("Enter"));

        runStep(QStringLiteral("STEP_GO_BACK"), &action, &table);
        QCOMPARE(action.value(QStringLiteral("kind")).toString(), QStringLiteral("go_back"));

        {
            Backend mcpBackend;
            QSignalSpy done(&mcpBackend, &Backend::completed);
            mcpBackend.askWithContext({
                {"question", QStringLiteral("STEP_MCP_CALL")},
                {"operate_tab", true},
                {"result_table", true},
                {"browser_state", QJsonObject{
                    {"page", "https://lenovo.example/edu"},
                    {"mcp_tools", QJsonArray{QJsonObject{
                        {"serverId", "srv-1"},
                        {"serverName", "Deals MCP"},
                        {"name", "lookup_deal"},
                        {"permission", "ask"}
                    }}}
                }}
            });
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
            QVERIFY(mcpBackend.succeeded());
            QCOMPARE(mcpBackend.action().value(QStringLiteral("kind")).toString(), QStringLiteral("mcp_call"));
            const QJsonObject mcpPayload = QJsonDocument::fromJson(
                mcpBackend.action().value(QStringLiteral("value")).toString().toUtf8()).object();
            QCOMPARE(mcpPayload.value(QStringLiteral("serverId")).toString(), QStringLiteral("srv-1"));
            QCOMPARE(mcpPayload.value(QStringLiteral("tool")).toString(), QStringLiteral("lookup_deal"));
        }

        runStep(QStringLiteral("STEP_DONE"), &action, &table);
        QCOMPARE(action.value(QStringLiteral("kind")).toString(), QStringLiteral("done"));
        QCOMPARE(table.value(QStringLiteral("rows")).toList().size(), 1);

        // Verify delegated worker role also supports save_item, press_key, and go_back.
        auto runWorkerStep = [](const QString &marker, QJsonObject *outAction) {
            Backend backend;
            QSignalSpy done(&backend, &Backend::completed);
            backend.askWithContext({
                {"question", marker},
                {"browser_role", "worker"},
                {"browser_state", QJsonObject{{"page", "https://lenovo.example/edu"}}}
            });
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
            QVERIFY(backend.succeeded());
            *outAction = backend.action();
        };
        runWorkerStep(QStringLiteral("STEP_SAVE_ITEM"), &action);
        QCOMPARE(action.value(QStringLiteral("kind")).toString(), QStringLiteral("save_item"));
        runWorkerStep(QStringLiteral("STEP_PRESS_KEY"), &action);
        QCOMPARE(action.value(QStringLiteral("kind")).toString(), QStringLiteral("press_key"));
        runWorkerStep(QStringLiteral("STEP_GO_BACK"), &action);
        QCOMPARE(action.value(QStringLiteral("kind")).toString(), QStringLiteral("go_back"));
    }

    void showcaseLenovoStoreDealComparisonPipeline() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        TaskScratchpad pad(dir.path(), true);
        const QString chatId = QStringLiteral("lenovo-showcase-chat");

        // Simulate multi-page deal collection after a manual SSO login pause.
        QVERIFY(pad.addItemFromJson(chatId, QStringLiteral(
            "{\"title\":\"ThinkPad T14s Gen 6\",\"category\":\"deal\",\"url\":\"https://lenovo.example/edu/t14s\","
            "\"fields\":{\"price\":\"1149 EUR\",\"ram\":\"32 GB\",\"cpu\":\"Ryzen AI 7\",\"display\":\"14 OLED\"}}"))
            .value(QStringLiteral("ok")).toBool());
        QVERIFY(pad.addItemFromJson(chatId, QStringLiteral(
            "{\"title\":\"ThinkPad X1 Carbon Gen 13\",\"category\":\"deal\",\"url\":\"https://lenovo.example/edu/x1c\","
            "\"fields\":{\"price\":\"1499 EUR\",\"ram\":\"32 GB\",\"cpu\":\"Core Ultra 7\",\"display\":\"14 2.8K\"}}"))
            .value(QStringLiteral("ok")).toBool());
        QVERIFY(pad.addItemFromJson(chatId, QStringLiteral(
            "{\"title\":\"Yoga Pro 7 Gen 10\",\"category\":\"deal\",\"url\":\"https://lenovo.example/edu/yoga7\","
            "\"fields\":{\"price\":\"999 EUR\",\"ram\":\"32 GB\",\"cpu\":\"Ryzen 7\",\"display\":\"14.5 3K\"}}"))
            .value(QStringLiteral("ok")).toBool());

        QCOMPARE(pad.itemCount(chatId), 3);
        const QVariantMap table = pad.toResultTable(chatId, QStringLiteral("Lenovo Education Deals"));
        QCOMPARE(table.value(QStringLiteral("title")).toString(), QStringLiteral("Lenovo Education Deals"));
        QCOMPARE(table.value(QStringLiteral("rows")).toList().size(), 3);
        QVERIFY(table.value(QStringLiteral("hasSources")).toBool());

        // Verify CSV and HTML/Slides report exports include collected prices and direct URLs.
        Workspace ws(dir.filePath(QStringLiteral("workspace.ini")));
        ws.setDownloadFolder(QUrl::fromLocalFile(dir.path()));
        const QString csv = ws.tableCsv(table);
        QVERIFY(csv.contains(QStringLiteral("ThinkPad T14s Gen 6")));
        QVERIFY(csv.contains(QStringLiteral("1149 EUR")));
        QVERIFY(csv.contains(QStringLiteral("https://lenovo.example/edu/t14s")));
        const QString htmlPath = ws.exportReportHtml(QStringLiteral("Lenovo Education Shortlist"),
                                                     QStringLiteral("Top 32 GB student laptop deals."), table);
        QVERIFY(QFileInfo::exists(htmlPath));
        QFile htmlFile(htmlPath);
        QVERIFY(htmlFile.open(QIODevice::ReadOnly));
        const QString html = QString::fromUtf8(htmlFile.readAll());
        QVERIFY(html.contains(QStringLiteral("Yoga Pro 7 Gen 10")));
        QVERIFY(html.contains(QStringLiteral("999 EUR")));
    }

    void showcaseMoodleCalendarDeadlineExtractionPipeline() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        TaskScratchpad pad(dir.path(), true);
        const QString chatId = QStringLiteral("moodle-showcase-chat");

        // Simulate multi-course Moodle deadline collection after university SSO login pause.
        QVERIFY(pad.addItemFromJson(chatId, QStringLiteral(
            "{\"title\":\"Algorithms Problem Set 4\",\"category\":\"event\",\"url\":\"https://moodle.example/mod/assign/4\","
            "\"fields\":{\"date\":\"2026-05-12\",\"startTime\":\"23:00\",\"endTime\":\"23:59\",\"course\":\"CS-201\",\"location\":\"Moodle\"}}"))
            .value(QStringLiteral("ok")).toBool());
        QVERIFY(pad.addItemFromJson(chatId, QStringLiteral(
            "{\"title\":\"Operating Systems Midterm\",\"category\":\"event\",\"url\":\"https://moodle.example/mod/quiz/9\","
            "\"fields\":{\"date\":\"2026-05-18\",\"startTime\":\"09:00\",\"endTime\":\"11:00\",\"course\":\"CS-310\",\"location\":\"Hall B123\"}}"))
            .value(QStringLiteral("ok")).toBool());

        QCOMPARE(pad.eventCount(chatId), 2);
        const QVariantMap icsExport = pad.exportIcs(chatId, dir.path());
        QVERIFY(icsExport.value(QStringLiteral("ok")).toBool());
        const QString icsPath = icsExport.value(QStringLiteral("path")).toString();
        QVERIFY(!icsPath.isEmpty());
        QVERIFY(QFileInfo::exists(icsPath));

        QFile icsFile(icsPath);
        QVERIFY(icsFile.open(QIODevice::ReadOnly));
        const QString ics = QString::fromUtf8(icsFile.readAll());
        QVERIFY(ics.contains(QStringLiteral("BEGIN:VCALENDAR")));
        QCOMPARE(ics.count(QStringLiteral("BEGIN:VEVENT")), 2);
        QVERIFY(ics.contains(QStringLiteral("SUMMARY:Algorithms Problem Set 4")));
        QVERIFY(ics.contains(QStringLiteral("SUMMARY:Operating Systems Midterm")));
        QVERIFY(ics.contains(QStringLiteral("DTSTART:20260518T090000")));
        QVERIFY(ics.contains(QStringLiteral("DTEND:20260518T110000")));
        QVERIFY(ics.contains(QStringLiteral("LOCATION:Hall B123")));

        const QVariantList items = pad.itemsForChat(chatId);
        QCOMPARE(items.size(), 2);
        const QUrl parsed = pad.googleCalendarEventUrl(items.at(1).toMap());
        QCOMPARE(parsed.host(), QStringLiteral("calendar.google.com"));
        const QUrlQuery q(parsed);
        QCOMPARE(q.queryItemValue(QStringLiteral("text")), QStringLiteral("Operating Systems Midterm"));
        QCOMPARE(q.queryItemValue(QStringLiteral("location")), QStringLiteral("Hall B123"));
        QCOMPARE(q.queryItemValue(QStringLiteral("dates")), QStringLiteral("20260518T090000/20260518T110000"));
    }
};

QTEST_MAIN(AgenticWorkflowsTests)
#include "agentic_workflows_tests.moc"
