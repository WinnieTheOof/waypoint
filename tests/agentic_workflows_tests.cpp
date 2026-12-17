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
        "if 'STEP_MANUAL' in prompt:\n"
        "    reply = {'answer': 'Please sign in to Lenovo Education Store, then click Continue.', 'open_url': '', 'find_text': '', 'action': {'kind': 'manual_step', 'target': 0, 'value': ''}, 'result_table': None}\n"
        "elif 'STEP_SAVE_ITEM' in prompt:\n"
        "    payload = json.dumps({'title': 'ThinkPad X1 Carbon', 'category': 'deal', 'url': 'https://lenovo.example/x1', 'fields': {'price': '1299 EUR', 'ram': '32GB'}})\n"
        "    reply = {'answer': 'Saved deal.', 'open_url': '', 'find_text': '', 'action': {'kind': 'save_item', 'target': 0, 'value': payload}, 'result_table': None}\n"
        "elif 'STEP_PRESS_KEY' in prompt:\n"
        "    reply = {'answer': 'Submitting search.', 'open_url': '', 'find_text': '', 'action': {'kind': 'press_key', 'target': 1, 'value': 'Enter'}, 'result_table': None}\n"
        "elif 'STEP_GO_BACK' in prompt:\n"
        "    reply = {'answer': 'Returning to deals list.', 'open_url': '', 'find_text': '', 'action': {'kind': 'go_back', 'target': 0, 'value': ''}, 'result_table': None}\n"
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
        QCOMPARE(ws.browserActionDecision(perms, {{QStringLiteral("kind"), QStringLiteral("press_key")}, {QStringLiteral("value"), QStringLiteral("Enter")}}, controls), QStringLiteral("allow"));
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
};

QTEST_GUILESS_MAIN(AgenticWorkflowsTests)
#include "agentic_workflows_tests.moc"
