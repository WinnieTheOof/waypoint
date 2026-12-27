#include "agentprovider.h"
#include "backend.h"
#include "browsersettings.h"
#include "chathistory.h"
#include "reportexport.h"
#include "resulttable.h"
#include "tablifecycle.h"
#include "theme.h"
#include "externallinks.h"
#include "translator.h"
#ifdef Q_OS_MACOS
#include "mac/menubar.h"
#endif
#include <QStyleHints>
#include "workspace.h"
#include "workspacecontext.h"
#include "libraryprojects.h"
#include "meetings.h"
#include "meetingcalendar.h"
#include "routinescheduler.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSValue>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QProcess>
#include <QScopeGuard>
#include <cstdlib>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

class BrowserPolishTests : public QObject {
    Q_OBJECT

private slots:
    void interruptedSessionSurvivesProcessExit() {
        const auto childPath = qEnvironmentVariable("WAYPOINT_TEST_INTERRUPTED_PROFILE");
        if (!childPath.isEmpty()) {
            Workspace store(childPath);
            QVERIFY(!store.beginSession());
            store.saveSessionTabs({
                QVariantMap{{"url", "https://example.org/active"}, {"active", true}},
                QVariantMap{{"url", "https://example.org/split"}, {"pinned", true}, {"split", true}},
                QVariantMap{{"url", "file:///tmp/ignored"}}
            });
            // Bypass destructors and event processing just after checkpointing.
            std::_Exit(17);
        }

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("workspace.ini");
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("WAYPOINT_TEST_INTERRUPTED_PROFILE", path);
        child.setProcessEnvironment(env);
        child.start(QCoreApplication::applicationFilePath(), {"interruptedSessionSurvivesProcessExit"});
        QVERIFY2(child.waitForFinished(), qPrintable(child.errorString()));
        QCOMPARE(child.exitCode(), 17);

        Workspace guest(path);
        guest.setPrivateMode(true);
        QVERIFY(!guest.beginSession());
        QVERIFY(guest.session().isEmpty());
        QVERIFY(guest.sessionTabs().isEmpty());
        guest.saveSession({"https://example.org/private"});
        guest.finishSession();

        Workspace recovered(path);
        QVERIFY(recovered.beginSession());
        const auto tabs = recovered.sessionTabs();
        QCOMPARE(tabs.size(), 2);
        QCOMPARE(tabs[0].toMap().value("url").toString(), QString("https://example.org/split"));
        QVERIFY(tabs[0].toMap().value("split").toBool());
        QVERIFY(tabs[1].toMap().value("active").toBool());
        recovered.finishSession();
        Workspace normal(path);
        QVERIFY(!normal.beginSession());
        QCOMPARE(normal.sessionTabs(), tabs);
        normal.finishSession();
    }

    void externalLinksWaitForRestore() {
        QObject target;
        ExternalLinks links;
        target.installEventFilter(&links);
        QSignalSpy opened(&links, &ExternalLinks::openRequested);
        auto send = [&](const QString &address) {
            QFileOpenEvent event{QUrl(address)};
            QCoreApplication::sendEvent(&target, &event);
        };
        send("file:///tmp/test");
        send("javascript:alert(1)");
        send("https:///missing-host");
        send("http://one.test/");
        send("https://two.test/");
        QVERIFY(opened.isEmpty());
        links.setReady();
        links.setReady();
        QCOMPARE(opened.size(), 2);
        QCOMPARE(opened.at(0).first().toUrl(), QUrl("http://one.test/"));
        QCOMPARE(opened.at(1).first().toUrl(), QUrl("https://two.test/"));
        send("ftp://ignored.test/");
        send("https://three.test/");
        QCOMPARE(opened.size(), 3);
        QCOMPARE(opened.last().first().toUrl(), QUrl("https://three.test/"));
    }

#ifdef Q_OS_MACOS
    void macLinksForwardToRegularProfile() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("links.sock");
        ExternalLinks regular, other;
        QVERIFY(regular.listen(path));
        other.forwardTo(path);
        QSignalSpy opened(&regular, &ExternalLinks::openRequested);
        other.setReady();
        const QUrl url("https://example.test/a%20b?q=a%26b#section");
        other.enqueue(url);
        QCoreApplication::processEvents();
        QVERIFY(opened.isEmpty());
        regular.setReady();
        QTRY_COMPARE(opened.size(), 1);
        QCOMPARE(opened.first().first().toUrl(), url);
    }

    void macAppearanceAndLocale() {
        Theme theme;
        auto *hints = QGuiApplication::styleHints();
        QCOMPARE(theme.light(), hints->colorScheme() == Qt::ColorScheme::Light);
        QSignalSpy changes(&theme, &Theme::changed);
        for (auto scheme : {Qt::ColorScheme::Light, Qt::ColorScheme::Dark}) {
            QVERIFY(QMetaObject::invokeMethod(hints, "colorSchemeChanged", Q_ARG(Qt::ColorScheme, scheme)));
            QCOMPARE(theme.light(), scheme == Qt::ColorScheme::Light);
            QCOMPARE(theme.background().lightness() > theme.foreground().lightness(), theme.light());
        }
        QVERIFY(!changes.isEmpty());
        QTemporaryDir catalogs;
        QVERIFY(catalogs.isValid());
        const QLocale previous;
        const auto direction = QGuiApplication::layoutDirection();
        const auto restore = qScopeGuard([&] {
            QLocale::setDefault(previous);
            QGuiApplication::setLayoutDirection(direction);
        });
        Translator translator({}, catalogs.path());
        QCOMPARE(translator.language(), QString("en"));
        QCOMPARE(QLocale(), QLocale::system());
    }
#endif
    void workspaceContextTracksOnlyProfileData() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto data = dir.filePath("meetings");
        QSettings seed(data + "/meetings.ini", QSettings::IniFormat);
        seed.setValue("records", QVariantList{
            QVariantMap{{"id", "memo"}, {"dictation", true}, {"keyPoints", QStringList{"Private words"}}},
            QVariantMap{{"id", "review"}, {"title", "Planning"}, {"state", "transcribed"},
                        {"keyPoints", QStringList{"Start in May"}}, {"summary", "Long summary"}}});
        seed.setValue("tasks", QVariantList{QVariantMap{{"id", "a"}, {"text", "Order parts"}, {"meetingId", "review"}}});
        seed.sync();
        Workspace store(dir.filePath("workspace.ini"));
        Meetings recorder(store, data, true);
        LibraryProjects library(dir.path(), false);
        WorkspaceContext context(dir.path(), false, store, recorder, library);
        QVERIFY(!context.failed());
        const auto read = [&]() {
            QFile file(context.path());
            return file.open(QFile::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        QVERIFY(read().contains("- [ ] Order parts — Planning"));
        QVERIFY(read().contains("Start in May"));
        QVERIFY(!read().contains("Private words"));
        QVERIFY(!read().contains("Long summary"));
        QVERIFY(!(QFile::permissions(context.path()) & (QFile::ReadOther | QFile::ReadGroup)));
        store.saveCompanion("Editor", "Edit drafts");
        QVERIFY(store.saveMemory("Editor", "Only for Editor"));
        QVERIFY(store.saveMemory({}, "Käytä suomea"));
        library.createProject("New launch", "Draft release notes");
        recorder.setTaskDone("a", true);
        QVERIFY(read().contains("- [x] Order parts"));
        QVERIFY(read().contains("New launch — Draft release notes"));
        QVERIFY(read().contains("Käytä suomea"));
        QVERIFY(!read().contains("Only for Editor"));
        QCOMPARE(context.preview(), read());
        const auto saved = read();
        context.setIncluded("notes", false);
        context.setIncluded("meetings", false);
        context.setIncluded("projects", false);
        QVERIFY(context.preview().contains("Order parts"));
        QVERIFY(!context.preview().contains("Planning"));
        QVERIFY(!context.preview().contains("Start in May"));
        QVERIFY(!context.preview().contains("New launch"));
        QVERIFY(!context.preview().contains("Käytä suomea"));
        context.setIncluded("tasks", false);
        QVERIFY(context.preview().isEmpty());
        context.refresh();
        QCOMPARE(read(), saved);
        context.setIncluded("notes", true);
        QVERIFY(context.preview().contains("Käytä suomea"));
        QVERIFY(!context.preview().contains("Order parts"));
        WorkspaceContext guest(dir.path(), true, store, recorder, library);
        guest.refresh();
        QVERIFY(guest.preview().isEmpty() && guest.path().isEmpty());
        QCOMPARE(read(), saved);
        recorder.removeTask("a");
        QVERIFY(!read().contains("Order parts"));
        recorder.reset();
        QVERIFY(!read().contains("Start in May"));
        QVERIFY(read().contains("Käytä suomea"));
        store.reset();
        library.reset();
        QVERIFY(!QFileInfo::exists(context.path()));
        QVERIFY(QDir().mkdir(context.path()));
        QVERIFY(recorder.addTask("Try again"));
        QVERIFY(context.failed());
        QVERIFY(QDir().rmdir(context.path()));
        context.refresh();
        QVERIFY(!context.failed());
        QVERIFY(read().contains("Try again"));
        QFile unrelated(context.path());
        QVERIFY(unrelated.open(QFile::WriteOnly));
        unrelated.write("Keep this file");
        unrelated.close();
        context.refresh();
        QVERIFY(context.failed());
        recorder.reset();
        QCOMPARE(read(), QString("Keep this file"));
    }

    void workspaceContextBoundsOnlyTheAttachment() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QSettings seed(dir.filePath("meetings/meetings.ini"), QSettings::IniFormat);
        QVariantList tasks;
        for (int i = 0; i < 80; ++i)
            tasks.append(QVariantMap{{"text", QString::number(i) + QString(200, 'a')}});
        seed.setValue("tasks", tasks);
        seed.sync();
        Workspace store(dir.filePath("workspace.ini"));
        Meetings recorder(store, dir.filePath("meetings"), true);
        LibraryProjects library(dir.path(), false);
        WorkspaceContext context(dir.path(), false, store, recorder, library);
        QVERIFY(context.truncated());
        QVERIFY(context.preview().size() <= 12000);
        QVERIFY(context.preview().trimmed().endsWith(QString(200, 'a')));
        library.createProject("Keep this section", "Project brief");
        QVERIFY(context.preview().contains("Project brief"));
        QVERIFY(context.preview().contains("- [ ] 0"));
        QVERIFY(context.preview().size() <= 12000);
        context.setIncluded("tasks", false);
        QVERIFY(!context.truncated());
        QVERIFY(!context.preview().contains("- [ ] 0"));
        QFile file(context.path());
        QVERIFY(file.open(QFile::ReadOnly));
        QVERIFY(file.readAll().contains("- [ ] 79"));
    }

    void routineEditsSurviveRestartAndRejectStaleSchedules() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath("workspace.ini"));
        const auto path = dir.filePath("routines.ini");
        const auto first = QDateTime::currentDateTime().addDays(1);
        const auto next = first.addSecs(3600).toMSecsSinceEpoch();
        QString id;
        {
            RoutineScheduler routines(store, path, true);
            QVERIFY(routines.add("Daily", "Weather", first, 1440));
            id = routines.routines().first().toMap().value("id").toString();
            routines.toggle(id);
            QVERIFY(routines.edit(id, "Weekly", "Forecast", first.toMSecsSinceEpoch(), next, 10080));
            QVERIFY(!routines.edit(id, "Stale", "Old editor", first.toMSecsSinceEpoch(), next, 60));
            QVERIFY(!routines.edit(id, "", "Invalid", next, next, 60));
            QVERIFY(!routines.edit(id, "Test", "Invalid", next, next, 42));
            QVERIFY(!routines.edit(id, "Test", "Invalid", next, 1, 60));
        }
        RoutineScheduler restored(store, path, true);
        QCOMPARE(restored.routines().size(), 1);
        const auto row = restored.routines().first().toMap();
        QCOMPARE(row.value("id").toString(), id);
        QCOMPARE(row.value("name").toString(), QString("Weekly"));
        QCOMPARE(row.value("question").toString(), QString("Forecast"));
        QCOMPARE(row.value("next").toLongLong(), next);
        QCOMPARE(row.value("interval").toInt(), 10080);
        QVERIFY(row.value("paused").toBool());
        restored.remove(id);
        QVERIFY(!restored.edit(id, "Gone", "No", next, next, 60));
    }

    void interruptedRoutinesReconcileTheirOwnJournalEntries() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("routines.ini");
        const auto profile = dir.filePath("workspace.ini");
        QVariantMap first{{"id", "first"}, {"name", "Same"}, {"question", "Compare prices"},
                          {"next", 0}, {"state", "running"}, {"companion", "Scout"},
                          {"run", QVariantMap{{"runId", "a"}, {"provider", "claude"}, {"scheduled", true}}}};
        auto second = first;
        second["id"] = "second";
        second["run"] = QVariantMap{{"runId", "b"}, {"provider", "gemini"}, {"scheduled", false}};
        {
            QSettings seed(path, QSettings::IniFormat);
            seed.setValue("routines", QVariantList{first, second});
            Workspace store(profile);
            store.recordRun("Compare prices", "research", "finished", "Older task without an ID");
            second["state"] = "finished";
            store.recordRoutineRun(second, "Already stored");
        }
        for (int attempt = 0; attempt < 2; ++attempt) {
            Workspace store(profile);
            RoutineScheduler scheduler(store, path, true);
            QCOMPARE(scheduler.routines().size(), 2);
            QCOMPARE(scheduler.routines().first().toMap().value("state").toString(), QString("interrupted"));
            QCOMPARE(scheduler.routines().last().toMap().value("state").toString(), QString("finished"));
            QVERIFY(!scheduler.running());
            QCOMPARE(store.runs().size(), 3);
            const auto interrupted = store.runs().first().toMap();
            QCOMPARE(interrupted.value("routineId").toString(), QString("first"));
            QCOMPARE(interrupted.value("provider").toString(), QString("claude"));
            QCOMPARE(interrupted.value("state").toString(), QString("interrupted"));
            QCOMPARE(store.runs().at(1).toMap().value("runId").toString(), QString("b"));
            QVERIFY(!store.runs().last().toMap().contains("routineId"));
            QVERIFY(store.reports().isEmpty());
        }
    }

    void calendarExpandsLocalDaysAndHonorsChanges() {
        QTemporaryDir dir;
        const auto path = dir.filePath("team.ics");
        QFile calendar(path);
        QVERIFY(calendar.open(QIODevice::WriteOnly));
        calendar.write("BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
            "BEGIN:VEVENT\r\nUID:team\r\nDTSTART;TZID=Europe/Helsinki:20260327T100000\r\n"
            "SUMMARY:Weekly\\, plan\r\n ning\r\nRRULE:FREQ=WEEKLY;BYDAY=MO,WE,FR;COUNT=4\r\n"
            "EXDATE;TZID=Europe/Helsinki:20260401T100000\r\nBEGIN:VALARM\r\nSUMMARY:private alarm\r\nEND:VALARM\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:team\r\nRECURRENCE-ID;TZID=Europe/Helsinki:20260330T100000\r\n"
            "DTSTART:20260330T120000Z\r\nSUMMARY:Moved\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:daily\r\nDTSTART:20260327T090000Z\r\nSUMMARY:Check\r\n"
            "RRULE:FREQ=DAILY;INTERVAL=2;UNTIL=20260331T090000Z\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:daily\r\nRECURRENCE-ID:20260329T090000Z\r\nSTATUS:CANCELLED\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:all\r\nDTSTART;VALUE=DATE:20260327\r\nSUMMARY:All day\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:unknown\r\nDTSTART:20260327T090000Z\r\nSUMMARY:Monthly\r\n"
            "RRULE:FREQ=MONTHLY\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
        calendar.close();
        const auto time = QDateTime::fromString("2026-03-27T07:50:00Z", Qt::ISODate);
        const auto result = MeetingCalendar::read(path, time);
        const auto rows = result.value("events").toList();
        QCOMPARE(result.value("skipped").toInt(), 2);
        QCOMPARE(rows.size(), 5);
        QCOMPARE(rows.first().toMap().value("title").toString(), QString("Weekly, planning"));
        QVERIFY(rows.first().toMap().value("due").toBool());
        QCOMPARE(rows[2].toMap().value("title").toString(), QString("Moved"));
        QCOMPARE(rows[4].toMap().value("start").toLongLong(),
                 QDateTime::fromString("2026-04-03T07:00:00Z", Qt::ISODate).toMSecsSinceEpoch());
        QVERIFY(MeetingCalendar::read(path, time.addDays(7)).value("events").toList().isEmpty());
    }

    void calendarNeedsConsentAndNeverRunsAnAgentSilently() {
        QTemporaryDir dir;
        const auto path = dir.filePath("events.ics");
        const auto state = dir.filePath("calendar.ini");
        const auto settings = dir.filePath("routines.ini");
        Workspace store(dir.filePath("workspace.ini"));
        Meetings meetings(store, dir.filePath("meetings"), true);
        AgentProviderRegistry providers(dir.path(), false);
        QVERIFY(providers.setActiveProvider("codex"));
        const auto save = [&](int delay, bool cancel) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            const auto time = QDateTime::currentDateTimeUtc().addSecs(delay).toString("yyyyMMdd'T'hhmmss'Z'");
            file.write("BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:1234\nSUMMARY:Juniper private detail\nDTSTART:");
            file.write(time.toUtf8());
            if (cancel)
                file.write("\nSTATUS:CANCELLED");
            file.write("\nEND:VEVENT\nEND:VCALENDAR\n");
        };
        save(600, false);
        {
            MeetingCalendar calendar(state, true);
            RoutineScheduler scheduler(store, settings, true);
            scheduler.setProviderRegistry(&providers);
            scheduler.watchMeetings(meetings);
            scheduler.watchCalendar(calendar);
            QVERIFY(!scheduler.saveAgent({}, "Prep", "Check public releases", "calendar", "juniper", true));
            QVERIFY(scheduler.saveAgent({}, "Prep", "Check public releases", "calendar", "juniper", false));
            calendar.preview(QUrl("https://example.org/feed.ics"));
            QVERIFY(!calendar.error().isEmpty());
            calendar.preview(QUrl::fromLocalFile(path));
            QTRY_VERIFY(!calendar.busy());
            QCOMPARE(calendar.events().size(), 1);
            QVERIFY(!calendar.connected() && calendar.reminder().isEmpty());
            QCOMPARE(scheduler.pendingCount(), 0);
            QVERIFY(calendar.confirm());
            QTRY_COMPARE(scheduler.pendingCount(), 1);
            QVERIFY(meetings.addTask("Unrelated"));
            QCOMPARE(scheduler.pendingCount(), 1);
            const auto id = calendar.reminder().value("id").toString();
            QVERIFY(!id.isEmpty());
            calendar.dismiss(id);
            scheduler.dismiss(scheduler.routines().first().toMap().value("id").toString());
            calendar.refresh();
            QTRY_VERIFY(!calendar.busy());
            QVERIFY(calendar.reminder().isEmpty());
            QCOMPARE(scheduler.pendingCount(), 0);
        }
        MeetingCalendar privateFeed(state, false);
        privateFeed.preview(QUrl::fromLocalFile(path));
        QVERIFY(!privateFeed.connected() && privateFeed.events().isEmpty());
        MeetingCalendar reopened(state, true);
        RoutineScheduler scheduler(store, settings, true);
        scheduler.watchCalendar(reopened);
        QTRY_VERIFY(!reopened.busy());
        QVERIFY(reopened.connected() && reopened.reminder().isEmpty());
        QCOMPARE(scheduler.pendingCount(), 0);
        save(720, false);
        reopened.refresh();
        QTRY_COMPARE(scheduler.pendingCount(), 1);
        save(720, true);
        reopened.refresh();
        QTRY_COMPARE(scheduler.pendingCount(), 0);
        QVERIFY(reopened.events().isEmpty());
        save(780, false);
        reopened.refresh();
        QTRY_COMPARE(scheduler.pendingCount(), 1);
        for (const auto &location : {settings, state}) {
            QFile file(location);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY(!file.readAll().contains("private detail"));
        }
        reopened.refresh();
        reopened.reset();
        QCoreApplication::processEvents();
        QVERIFY(!reopened.connected() && reopened.events().isEmpty());
        QCOMPARE(scheduler.pendingCount(), 0);
        QVERIFY(!scheduler.running() && store.runs().isEmpty());
        QVERIFY(QFileInfo::exists(path));
    }

    void transcriptSearchStaysLocalAndDropsStaleMatches() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath("workspace.ini"));
        const auto data = dir.filePath("meetings");
        const auto first = QString(32, 'a');
        const auto second = QString(32, 'b');
        const auto voice = QString(32, 'c');
        QVariantList rows;
        for (const auto &id : {first, second, voice}) {
            const auto folder = QDir(data).filePath(id);
            QVERIFY(QDir().mkpath(folder));
            QFile text(QDir(folder).filePath("transcript.txt"));
            QVERIFY(text.open(QIODevice::WriteOnly));
            QVERIFY(text.write(id == second ? "Only second" : "Sällsynt") > 0);
            rows.append(QVariantMap{{"id", id}, {"dictation", id == voice}, {"state", "transcribed"}});
        }
        QSettings seed(data + "/meetings.ini", QSettings::IniFormat);
        seed.setValue("records", rows);
        seed.sync();
        Meetings off(store, data, false);
        off.searchTranscripts("second");
        QVERIFY(!off.searchingTranscripts() && off.transcriptMatches().isEmpty());
        Meetings meetings(store, data, true);
        meetings.searchTranscripts("second");
        meetings.searchTranscripts(" SÄLLSYNT ");
        QTRY_COMPARE(meetings.transcriptMatches(), QStringList{first});
        meetings.searchTranscripts("second");
        QVERIFY(meetings.transcriptMatches().isEmpty());
        QTRY_COMPARE(meetings.transcriptMatches(), QStringList{second});
        meetings.remove(second);
        QTRY_VERIFY(!meetings.searchingTranscripts());
        QVERIFY(meetings.transcriptMatches().isEmpty());
        meetings.searchTranscripts("Sällsynt");
        meetings.reset();
        QVERIFY(!meetings.searchingTranscripts());
        QVERIFY(meetings.transcriptMatches().isEmpty());
    }

    void eventAgentsReviewOnlyNewMatchesInThisProfile() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath("workspace.ini"));
        Meetings events(store, dir.filePath("meetings"), true);
        const auto path = dir.filePath("routines.ini");
        QVERIFY(events.addTask("Linux before agent"));
        QString id;
        {
            RoutineScheduler scheduler(store, path, true);
            scheduler.watchMeetings(events);
            QVERIFY(!scheduler.saveAgent({}, "Agent", "Question", "unknown", {}, false));
            QVERIFY(!scheduler.saveAgent({}, "Agent", "Question", "task", {}, true));
            QVERIFY(!scheduler.saveAgent({}, "Agent", "   ", "task", {}, false));
            QVERIFY(!scheduler.saveAgent({}, "Agent", "Question", "task", QString(121, 'a'), false));
            QVERIFY(scheduler.saveAgent({}, "Agent", "Question", "task", " Linux ", false));
            id = scheduler.routines().first().toMap().value("id").toString();
            QVERIFY(!scheduler.edit(id, "Time", "Question", 0, 0, 0));
            QVERIFY(events.addTask("Check printing"));
            QCOMPARE(scheduler.pendingCount(), 0);
            QVERIFY(events.addTask("Check LINUX private task detail"));
            QCOMPARE(scheduler.pendingCount(), 1);
            const auto first = scheduler.routines().first().toMap();
            QCOMPARE(first.value("pendingId"), events.tasks().first().toMap().value("id"));
            QVERIFY(events.addTask("Linux again"));
            QCOMPARE(scheduler.routines().first().toMap(), first);
            QFile rules(path);
            QVERIFY(rules.open(QIODevice::ReadOnly));
            QVERIFY(!rules.readAll().contains("private task detail"));
        }
        RoutineScheduler off(store, path, false);
        off.watchMeetings(events);
        QVERIFY(!off.saveAgent({}, "Private", "Question", "task", {}, false));
        QVERIFY(off.routines().isEmpty());
        RoutineScheduler restored(store, path, true);
        restored.watchMeetings(events);
        QCOMPARE(restored.pendingCount(), 1);
        auto source = restored.routines().first().toMap().value("pendingId").toString();
        events.setTaskDone(source, true);
        QCOMPARE(restored.pendingCount(), 0);
        events.setTaskDone(source, false);
        QCOMPARE(restored.pendingCount(), 0);
        restored.toggle(id);
        QVERIFY(events.addTask("Linux while paused"));
        QCOMPARE(restored.pendingCount(), 0);
        restored.toggle(id);
        QVERIFY(events.addTask("Linux after resume"));
        QCOMPARE(restored.pendingCount(), 1);
        events.removeTask(events.tasks().first().toMap().value("id").toString());
        QCOMPARE(restored.pendingCount(), 0);
        QVERIFY(events.addTask("Linux again"));
        QVERIFY(restored.saveAgent(id, "Updated", "New question", "task", {}, false));
        QCOMPARE(restored.pendingCount(), 0);
        QVERIFY(events.addTask("Any task"));
        QCOMPARE(restored.pendingCount(), 1);
        QCOMPARE(off.pendingCount(), 0);
        events.reset();
        QCOMPARE(restored.pendingCount(), 0);
        restored.reset();
        QVERIFY(restored.routines().isEmpty());
        QVERIFY(store.runs().isEmpty());
    }

    void queuedAgentNeverReplaysOnRestart() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath("workspace.ini"));
        Meetings events(store, dir.filePath("meetings"), true);
        AgentProviderRegistry providers(dir.path(), false);
        QVERIFY(providers.setActiveProvider("codex"));
        const auto path = dir.filePath("routines.ini");
        {
            RoutineScheduler scheduler(store, path, true);
            scheduler.setProviderRegistry(&providers);
            scheduler.watchMeetings(events);
            QVERIFY(scheduler.saveAgent({}, "Agent", "Question", "task", {}, true));
            QVERIFY(events.addTask("Before close"));
            QVERIFY(scheduler.routines().first().toMap().value("queued").toBool());
        }
        RoutineScheduler restored(store, path, true);
        restored.setProviderRegistry(&providers);
        restored.watchMeetings(events);
        QCoreApplication::processEvents();
        QCOMPARE(restored.pendingCount(), 1);
        QVERIFY(!restored.running());
        QVERIFY(store.runs().isEmpty());
    }

    void routineExamplesAreDraftsUntilScheduled() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath("workspace.ini"));
        const auto path = dir.filePath("routines.ini");
        RoutineScheduler routines(store, path, true);
        QQmlEngine engine;
        QQuickWindow window;
        window.resize(720, 500);
        engine.rootContext()->setContextProperty("routineScheduler", &routines);
        engine.rootContext()->setContextProperty("workspace", &store);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QFINDTESTDATA("../src/RoutinesPane.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        auto shell = engine.evaluate("({ setupDeferred: false, requireProvider: () => true })");
        const QScopedPointer<QObject> pane(component.createWithInitialProperties({
            {"privateWindow", false}, {"shell", QVariant::fromValue(shell)}
        }));
        QVERIFY2(pane, qPrintable(component.errorString()));
        auto *root = qobject_cast<QQuickItem *>(pane.data());
        QVERIFY(root);
        root->setParentItem(window.contentItem());
        root->setSize(QSizeF(340, 420));
        window.show();
        auto *examples = root->findChild<QQuickItem *>("routineExamples");
        auto *editor = root->findChild<QObject *>("routineEditor");
        QVERIFY(examples && examples->isVisible() && editor);
        auto *form = editor->property("contentItem").value<QQuickItem *>();
        auto *footer = editor->property("footer").value<QQuickItem *>();
        QVERIFY(form && footer);
        auto *name = form->findChild<QObject *>("routineName");
        auto *question = form->findChild<QObject *>("routineQuestion");
        auto *interval = form->findChild<QObject *>("routineInterval");
        auto *save = footer->findChild<QObject *>("saveRoutine");
        QVERIFY(name && question && interval && save);

        const QList<QPair<QString, int>> presets{
            {"notesComparisonExample", 0}, {"scienceBriefingExample", 1440}, {"browserUpdatesExample", 10080}
        };
        for (const auto &[id, minutes] : presets) {
            auto *example = examples->findChild<QQuickItem *>(id);
            QVERIFY(example);
            QCOMPARE(example->property("minutes").toInt(), minutes);
            QVERIFY(QMetaObject::invokeMethod(example, "click"));
            QTRY_VERIFY(editor->property("opened").toBool());
            QCOMPARE(name->property("text"), example->property("text"));
            QCOMPARE(question->property("text"), example->property("question"));
            QCOMPARE(interval->property("currentText"), example->property("frequency"));
            QVERIFY(routines.routines().isEmpty());
            if (minutes == 10080)
                break;
            QVERIFY(QMetaObject::invokeMethod(editor, "reject"));
            QTRY_VERIFY(!editor->property("visible").toBool());
            QVERIFY(routines.routines().isEmpty());
        }
        name->setProperty("text", "Weekly browser check");
        question->setProperty("text", "What changed this week?");
        QVERIFY(QMetaObject::invokeMethod(save, "click"));
        QTRY_VERIFY(!editor->property("visible").toBool());
        QVERIFY(!examples->isVisible());
        QCOMPARE(routines.routines().size(), 1);
        const auto saved = routines.routines().first().toMap();
        QCOMPARE(saved.value("name").toString(), QString("Weekly browser check"));
        QCOMPARE(saved.value("question").toString(), QString("What changed this week?"));
        QCOMPARE(saved.value("interval").toInt(), 10080);
        QVERIFY(saved.value("next").toLongLong() > QDateTime::currentMSecsSinceEpoch());
        QVERIFY(!routines.running() && store.runs().isEmpty());
        routines.remove(saved.value("id").toString());
        QTRY_VERIFY(examples->isVisible());
        root->setProperty("privateWindow", true);
        QVERIFY(!examples->isVisible());
    }

    void calendarProjectsLocalDaysWithoutChangingTheSchedule() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath("workspace.ini"));
        RoutineScheduler routines(store, dir.filePath("routines.ini"), true);
        const auto tomorrow = QDateTime(QDate::currentDate().addDays(1), QTime(10, 0));
        QVERIFY(routines.add("Once", "First", tomorrow, 0));
        QVERIFY(routines.add("Repeat", "Check news", tomorrow.addSecs(3600), 60));
        QVERIFY(routines.add("Paused", "Wait", tomorrow, 1440));
        routines.toggle(routines.routines().first().toMap().value("id").toString());
        QVERIFY(routines.saveAgent({}, "Agent", "Upcoming", "meeting", {}, false));
        const auto before = routines.routines();
        QQmlEngine engine;
        QQuickWindow window;
        window.resize(360, 640);
        engine.rootContext()->setContextProperty("routineScheduler", &routines);
        engine.rootContext()->setContextProperty("workspace", &store);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QFINDTESTDATA("../src/RoutinesPane.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const QScopedPointer<QObject> pane(component.createWithInitialProperties({
            {"privateWindow", false}, {"shell", QVariantMap{{"setupDeferred", true}}}
        }));
        QVERIFY2(pane, qPrintable(component.errorString()));
        auto *root = qobject_cast<QQuickItem *>(pane.data());
        root->setParentItem(window.contentItem());
        root->setSize(window.size());
        window.show();
        auto *filter = root->findChild<QObject *>("routineFilter");
        auto *results = root->findChild<QObject *>("routineResults");
        auto *week = root->findChild<QQuickItem *>("routineWeek");
        auto *search = root->findChild<QObject *>("routineSearch");
        QVERIFY(filter && results && week && search);
        QCOMPARE(results->property("count").toInt(), 4);
        filter->setProperty("currentIndex", 6);
        QTRY_VERIFY(week->isVisible());
        QCOMPARE(results->property("count").toInt(), 0);
        week->setProperty("selectedDay", 1);
        QTRY_COMPARE(results->property("count").toInt(), 2);
        const auto rows = engine.newQObject(results).property("model").toVariant().toList();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toMap().value("name").toString(), QString("Once"));
        QCOMPARE(rows.last().toMap().value("firstOnDay").toLongLong(), tomorrow.addSecs(3600).toMSecsSinceEpoch());
        QCOMPARE(rows.last().toMap().value("runsOnDay").toInt(), 13);
        if (const auto folder = qEnvironmentVariable("WAYPOINT_TEST_UI_DIR"); !folder.isEmpty()) {
            QTest::qWait(150);
            QVERIFY(window.grabWindow().save(QDir(folder).filePath("calendar.png")));
        }
        search->setProperty("text", "First");
        QCOMPARE(results->property("count").toInt(), 1);
        week->setProperty("selectedDay", 2);
        QCOMPARE(results->property("count").toInt(), 0);
        search->setProperty("text", "");
        QCOMPARE(results->property("count").toInt(), 1);
        QCOMPARE(routines.routines(), before);
        auto *remove = root->findChild<QObject *>("removeRoutineDialog");
        QVERIFY(remove);
        root->setProperty("pendingRemoval", rows.first());
        QVERIFY(QMetaObject::invokeMethod(remove, "open"));
        QTRY_VERIFY(remove->property("opened").toBool());
        QVERIFY(remove->property("height").toReal() > 0);
        QVERIFY(QMetaObject::invokeMethod(remove, "reject"));
        QTRY_VERIFY(!remove->property("visible").toBool());
        QCOMPARE(routines.routines(), before);
    }

    void routineSearchAndStatusCombine() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath("workspace.ini"));
        const auto path = dir.filePath("routines.ini");
        QSettings seed(path, QSettings::IniFormat);
        seed.setValue("routines", QVariantList{QVariantMap{{"id", "past"}, {"name", "Old run"}, {"question", "Compare prices"},
                                                         {"state", "finished"}, {"next", 0}}});
        seed.sync();
        RoutineScheduler routines(store, path, true);
        QVERIFY(routines.edit("past", "Updated run", "Compare prices", 0, 0, 0));
        QCOMPARE(routines.routines().first().toMap().value("next").toLongLong(), 0);
        QCOMPARE(routines.routines().first().toMap().value("state").toString(), QString("finished"));
        auto future = QDateTime::currentDateTime().addDays(1);
        QVERIFY(routines.add("Prices", "Check news", future, 60));
        store.saveCompanion("Scout", "Do not copy this instruction");
        QVERIFY(routines.add("Weekly", "Track prices", future, 60));
        routines.toggle(routines.routines().first().toMap().value("id").toString());
        QQmlEngine engine;
        QQuickWindow window;
        window.resize(720, 500);
        engine.rootContext()->setContextProperty("routineScheduler", &routines);
        engine.rootContext()->setContextProperty("workspace", &store);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QFINDTESTDATA("../src/RoutinesPane.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const QScopedPointer<QObject> pane(component.createWithInitialProperties({
            {"privateWindow", false}, {"shell", QVariantMap{{"setupDeferred", true}}}
        }));
        QVERIFY2(pane, qPrintable(component.errorString()));
        auto *paneItem = qobject_cast<QQuickItem *>(pane.data());
        QVERIFY(paneItem);
        paneItem->setParentItem(window.contentItem());
        paneItem->setSize(QSizeF(420, 500));
        window.show();
        auto *search = pane->findChild<QObject *>("routineSearch");
        auto *filter = pane->findChild<QObject *>("routineFilter");
        auto *results = pane->findChild<QObject *>("routineResults");
        QVERIFY(search && filter && results);
        search->setProperty("text", " PRICES ");
        QCOMPARE(results->property("count").toInt(), 3);
        for (int i = 1; i <= 3; ++i) {
            filter->setProperty("currentIndex", i);
            QCOMPARE(results->property("count").toInt(), 1);
        }
        search->setProperty("text", "Weekly");
        QCOMPARE(results->property("count").toInt(), 0);
        auto *examples = pane->findChild<QQuickItem *>("routineExamples");
        QVERIFY(examples && !examples->isVisible());
        filter->setProperty("currentIndex", 2);
        QCOMPARE(results->property("count").toInt(), 1);

        search->setProperty("text", "scout");
        QCOMPARE(results->property("count").toInt(), 1);
        const auto before = routines.routines().first();
        auto run = before.toMap();
        run["state"] = "finished";
        store.recordRoutineRun(run, "Own report");
        auto unrelated = run;
        unrelated["id"] = "different";
        store.recordRoutineRun(unrelated, "Same name, different routine");
        store.recordRun("Track prices", "research", "finished", "No routine ID");
        QVERIFY(QMetaObject::invokeMethod(pane.data(), "openEditor", Q_ARG(QVariant, before)));
        auto *editor = pane->findChild<QObject *>("routineEditor");
        QVERIFY(editor);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *form = editor->property("contentItem").value<QQuickItem *>();
        QVERIFY(form);
        auto *name = form->findChild<QObject *>("routineName");
        auto *keep = form->findChild<QObject *>("keepRoutineTime");
        auto *footer = editor->property("footer").value<QQuickItem *>();
        QVERIFY(footer);
        auto *save = footer->findChild<QObject *>("saveRoutine");
        QVERIFY(name && keep && save);
        QCOMPARE(name->property("text").toString(), QString("Weekly"));
        QVERIFY(keep->property("checked").toBool());
        name->setProperty("text", "Morning check");
        QVERIFY(QMetaObject::invokeMethod(save, "click"));
        QTRY_VERIFY(!editor->property("visible").toBool());
        const auto after = routines.routines().first().toMap();
        QCOMPARE(after.value("name").toString(), QString("Morning check"));
        QCOMPARE(after.value("id"), before.toMap().value("id"));
        QCOMPARE(after.value("next"), before.toMap().value("next"));
        QVERIFY(after.value("paused").toBool());
        QCOMPARE(results->property("count").toInt(), 3);
        const auto id = after.value("id");
        QVERIFY(QMetaObject::invokeMethod(pane.data(), "openHistory", Q_ARG(QVariant, id)));
        auto *history = pane->findChild<QObject *>("routineHistoryDialog");
        QVERIFY(history);
        QTRY_VERIFY(history->property("opened").toBool());
        auto *content = history->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        auto *historyList = content->findChild<QObject *>("routineHistoryList");
        QVERIFY(historyList);
        QCOMPARE(historyList->property("count").toInt(), 1);
        run["state"] = "failed";
        store.recordRoutineRun(run, "Provider exited");
        QCOMPARE(historyList->property("count").toInt(), 2);
        routines.remove(id.toString());
        QTRY_VERIFY(!history->property("visible").toBool());
        QCOMPARE(historyList->property("count").toInt(), 0);
        QVERIFY(pane->setProperty("privateWindow", true));
        const auto otherId = routines.routines().first().toMap().value("id");
        QVERIFY(QMetaObject::invokeMethod(pane.data(), "openHistory", Q_ARG(QVariant, otherId)));
        QVERIFY(!history->property("visible").toBool());
    }

    void modelPickerCannotActivateMissingTools() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto oldPath = qgetenv("PATH");
        const auto restore = qScopeGuard([&] { qputenv("PATH", oldPath); });
        qputenv("PATH", directory.path().toUtf8());
        AgentProviderRegistry registry(directory.path(), false);
        QQmlEngine engine;
        const auto source = QFINDTESTDATA("../src/ModelPickerDialog.qml");
        QQmlComponent component(&engine, QUrl::fromLocalFile(source));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const QScopedPointer<QObject> dialog(component.createWithInitialProperties({
            {"providers", QVariant::fromValue(&registry)}, {"prefs", QVariant::fromValue(nullptr)},
            {"catalog", QVariant::fromValue(nullptr)}
        }));
        QVERIFY2(dialog, qPrintable(component.errorString()));
        auto *apply = dialog->findChild<QObject *>("applyModelSelection");
        QVERIFY(apply);
        QVERIFY(!apply->property("enabled").toBool());
        QFile tool(directory.filePath("gemini"));
        QVERIFY(tool.open(QIODevice::WriteOnly));
        QVERIFY(tool.write("#!/bin/sh\nexit 0\n") > 0);
        tool.close();
        QVERIFY(tool.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        registry.refreshAvailability();
        dialog->setProperty("selectedProvider", "gemini");
        QTRY_VERIFY(apply->property("enabled").toBool());
        QVERIFY(tool.remove());
        QVERIFY(QMetaObject::invokeMethod(dialog.data(), "apply"));
        QVERIFY(!registry.configured());
        QVERIFY(!dialog->property("notice").toString().isEmpty());
        QVERIFY(!apply->property("enabled").toBool());
    }

    void dashboardFollowsRecordingWithoutOpeningTheLibrary() {
        QTemporaryDir directory;
        Theme theme(directory.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("theme", &theme);
        QQmlComponent fixture(&engine);
        fixture.setData(R"(
            import QtQuick
            QtObject {
                property string state: "recording"
                property string activeId: "current"
                property string notice: ""
                property int elapsed: 125
                property bool captureActive: state !== "idle"
                property var entries: [
                    {id: "current", title: "Design review", state: "capturing"},
                    {id: "past", title: "Team sync", summary: "Review mockups", state: "transcribed"}
                ]
                function pause() { state = "paused" }
                function resume() { state = "recording" }
                function finishRecording() { state = "idle" }
            }
        )", QUrl());
        QScopedPointer<QObject> recorder(fixture.create());
        QVERIFY2(recorder, qPrintable(fixture.errorString()));
        const auto source = QFINDTESTDATA("../src/MeetingPanel.qml");
        QQmlComponent component(&engine, QUrl::fromLocalFile(source));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const QScopedPointer<QObject> panel(component.createWithInitialProperties({
            {"recorder", QVariant::fromValue(recorder.data())}, {"compact", true}, {"width", 320}
        }));
        QVERIFY2(panel, qPrintable(component.errorString()));
        QCOMPARE(panel->property("clock").toString(), QString("2:05"));
        QVERIFY(panel->property("stacked").toBool());
        auto *pause = panel->findChild<QObject *>("dashboardPause");
        auto *save = panel->findChild<QObject *>("dashboardSave");
        auto *details = panel->findChild<QObject *>("meetingDetails");
        QVERIFY(pause && save && details);
        QSignalSpy opened(panel.data(), SIGNAL(showMeeting(QString)));
        QVERIFY(QMetaObject::invokeMethod(pause, "click"));
        QCOMPARE(recorder->property("state").toString(), QString("paused"));
        QVERIFY(QMetaObject::invokeMethod(pause, "click"));
        QCOMPARE(recorder->property("state").toString(), QString("recording"));
        QVERIFY(QMetaObject::invokeMethod(save, "click"));
        QCOMPARE(recorder->property("state").toString(), QString("idle"));
        QVERIFY(!panel->property("capturing").toBool());
        QVERIFY(opened.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(details, "click"));
        QCOMPARE(opened.size(), 1);
        QCOMPARE(opened.at(0).at(0).toString(), QString("past"));
    }

    void universalSearchOnlyOffersSelectableTabs() {
        QQmlEngine engine;
        const auto source = QFINDTESTDATA("../src/UniversalSearchDialog.qml");
        QVERIFY(!source.isEmpty());
        QQmlComponent component(&engine, QUrl::fromLocalFile(source));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const auto shell = engine.evaluate("({canUseTab: id => id !== 3})");
        const QVariantList tabs{
            QVariantMap{{"tabId", 1}, {"heading", "Catalog overview"}},
            QVariantMap{{"tabId", 2}, {"heading", "Catalog here"}, {"ownerChat", "current"}},
            QVariantMap{{"tabId", 3}, {"heading", "Catalog elsewhere"}, {"ownerChat", "other"}},
            QVariantMap{{"tabId", 4}, {"heading", "Catalog worker"}, {"workerOrigin", "https://example.org"}}
        };
        const QScopedPointer<QObject> dialog(component.createWithInitialProperties({
            {"shell", QVariant::fromValue(shell)}, {"tabsModel", tabs}
        }));
        QVERIFY2(dialog, qPrintable(component.errorString()));
        auto *input = dialog->findChild<QObject *>("universalSearchInput");
        QVERIFY(input);
        input->setProperty("text", "catalog");
        const auto results = dialog->property("results").value<QJSValue>().toVariant().toList();
        QCOMPARE(results.size(), 2);
        for (const auto &result : results) {
            const auto id = result.toMap().value("payload").toMap().value("tabId").toInt();
            QVERIFY(id == 1 || id == 2);
        }
    }

    void universalSearchFindsLocalWorkOnlyInTheLinkedProfile() {
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl::fromLocalFile(QFINDTESTDATA("../src/UniversalSearchDialog.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const auto recorder = engine.evaluate("({entries: [{id:'m', title:'Planning', keyPoints:['Juniper budget']},"
            "{id:'voice', title:'Juniper dictation', dictation:true}], tasks: [{id:'t', text:'Juniper task'}]})");
        const auto rules = engine.evaluate("({routines: [{id:'r', name:'Watch', keyword:'Juniper', trigger:'task', question:'News'}]})");
        const auto feed = engine.evaluate("({connected:false, events:[{id:'e', title:'Juniper event', start:1000}]})");
        const QScopedPointer<QObject> dialog(component.createWithInitialProperties({
            {"meetingModel", QVariant::fromValue(recorder)}, {"calendarModel", QVariant::fromValue(feed)},
            {"routineModel", QVariant::fromValue(rules)}
        }));
        QVERIFY2(dialog, qPrintable(component.errorString()));
        auto *input = dialog->findChild<QObject *>("universalSearchInput");
        QVERIFY(input);
        const auto results = [&] { return dialog->property("results").value<QJSValue>().toVariant().toList(); };
        input->setProperty("text", "Juniper");
        QCOMPARE(results().size(), 3);
        auto calendar = feed;
        calendar.setProperty("connected", true);
        input->setProperty("text", "JUNIPER");
        QCOMPARE(results().size(), 4);
        QSet<QString> kinds;
        for (const auto &result : results()) {
            const auto row = result.toMap();
            kinds.insert(row.value("kind").toString());
            QCOMPARE(row.value("payload").toMap().keys(), QStringList{"id"});
        }
        QCOMPARE(kinds, (QSet<QString>{"event", "routine", "meeting", "task"}));
        dialog->setProperty("privateWindow", true);
        input->setProperty("text", "juniper");
        QVERIFY(results().isEmpty());
    }

    void settingsKeepRejectedUrlsAvailableForCorrection() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        BrowserSettings settings(dir.path(), true);
        settings.setSearchEngine("custom");
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("browserSettings", &settings);
        const auto source = QFINDTESTDATA("../src/SettingsPane.qml");
        QVERIFY(!source.isEmpty());
        QQmlComponent component(&engine, QUrl::fromLocalFile(source));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const QScopedPointer<QObject> pane(component.createWithInitialProperties({
            {"width", 660}, {"height", 500}, {"privateWindow", true}
        }));
        QVERIFY2(pane, qPrintable(component.errorString()));
        auto *search = pane->findChild<QObject *>("customSearchUrlField");
        auto *home = pane->findChild<QObject *>("homepageField");
        auto *saveSearch = pane->findChild<QObject *>("saveCustomSearchUrl");
        auto *saveHome = pane->findChild<QObject *>("saveHomepage");
        QVERIFY(search && home && saveSearch && saveHome);
        search->setProperty("text", "https://example.org/search?q=");
        QVERIFY(QMetaObject::invokeMethod(saveSearch, "click"));
        QVERIFY(!settings.customSearchUrlError().isEmpty());
        home->setProperty("text", "example.org");
        QVERIFY(QMetaObject::invokeMethod(saveHome, "click"));
        QVERIFY(!settings.homepageError().isEmpty());
        QCOMPARE(home->property("text").toString(), QString("example.org"));
        QCOMPARE(search->property("text").toString(), QString("https://example.org/search?q="));
        search->setProperty("text", " https://example.org/search?q=%s ");
        home->setProperty("text", " https://example.org ");
        QVERIFY(QMetaObject::invokeMethod(saveHome, "click"));
        QVERIFY(QMetaObject::invokeMethod(saveSearch, "click"));
        QVERIFY(settings.homepageError().isEmpty() && settings.customSearchUrlError().isEmpty());
        QCOMPARE(search->property("text").toString(), QString("https://example.org/search?q=%s"));
        QCOMPARE(home->property("text").toString(), QString("https://example.org"));
    }

    void silentCaptureProtectsTabAndDisablingSuspensionWakesIt() {
        TabLifecycle lifecycle;
        lifecycle.setIdleTimeoutMinutes(1);
        lifecycle.touchTab(1, 0);
        const QVariantList idle{QVariantMap{{"tabId", 1}}};
        const QVariantList capturing{QVariantMap{{"tabId", 1}, {"capturingMedia", true}}};
        QVERIFY(lifecycle.evaluateTabs(capturing, 90000).isEmpty());
        QVERIFY(lifecycle.evaluateTabs(idle, 100000).isEmpty());
        QCOMPARE(lifecycle.evaluateTabs(idle, 150000), QVariantList{1});
        QCOMPARE(lifecycle.suspendedCount(), 1);
        lifecycle.setIdleTimeoutMinutes(0);
        QCOMPARE(lifecycle.suspendedCount(), 0);
        QCOMPARE(lifecycle.tabState(1), QStringLiteral("active"));
    }

    void comparisonSortKeepsNumericOrderAndExportsTheDisplayedRows() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace workspace(dir.filePath("workspace.ini"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("workspace", &workspace);
        engine.rootContext()->setContextProperty("theme", QVariantMap{{"accent", "#2563eb"}});
        const auto row = [](const QString &name, const QString &price) {
            return QVariantMap{{"cells", QStringList{name, price}}};
        };
        const QVariantMap table = ResultTable::normalize({
            {"columns", QStringList{"Model", "Price"}},
            {"rows", QVariantList{row("A", "10 EUR"), row("B", "1 sold"),
                                  row("C", "2 EUR"), row("D", ""), row("E", "2 EUR")}}
        });
        const auto source = QFINDTESTDATA("../src/ResultTableCard.qml");
        QVERIFY(!source.isEmpty());
        QQmlComponent component(&engine, QUrl::fromLocalFile(source));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const QScopedPointer<QObject> card(component.createWithInitialProperties({
            {"width", 500}, {"table", table}, {"shell", QVariantMap{{"edge", "#888888"}}}
        }));
        QVERIFY2(card, qPrintable(component.errorString()));

        const auto csv = [&] {
            const auto view = card->property("csvTable").value<QJSValue>().toVariant().toMap();
            return workspace.tableCsv(view);
        };
        const QString header = "\"Model\",\"Price\"\r\n";
        QVERIFY(card->setProperty("sortColumn", 1));
        QCOMPARE(csv(), header + "\"C\",\"2 EUR\"\r\n\"E\",\"2 EUR\"\r\n\"A\",\"10 EUR\"\r\n\"B\",\"1 sold\"\r\n\"D\",\"\"\r\n");
        QVERIFY(card->setProperty("sortDescending", true));
        QCOMPARE(csv(), header + "\"B\",\"1 sold\"\r\n\"A\",\"10 EUR\"\r\n\"C\",\"2 EUR\"\r\n\"E\",\"2 EUR\"\r\n\"D\",\"\"\r\n");
        QVERIFY(card->setProperty("sortColumn", -1));
        QCOMPARE(csv(), workspace.tableCsv(table));
    }

    void tabLifecycleSuspendsIdleAndProtectsActivePinnedAudibleSplitWorker() {
        TabLifecycle lc;
        QCOMPARE(lc.idleTimeoutMinutes(), 30);
        QCOMPARE(lc.suspendedCount(), 0);
        QSignalSpy changedSpy(&lc, &TabLifecycle::changed);

        const qint64 t0 = 1000000;
        const qint64 t40m = t0 + 40LL * 60LL * 1000LL;

        // Seed 6 tabs at t0.
        for (int id = 1; id <= 6; ++id)
            lc.touchTab(id, t0);

        const QVariantList tabs{
            QVariantMap{{QStringLiteral("tabId"), 1}, {QStringLiteral("active"), true}},
            QVariantMap{{QStringLiteral("tabId"), 2}, {QStringLiteral("split"), true}},
            QVariantMap{{QStringLiteral("tabId"), 3}, {QStringLiteral("pinned"), true}},
            QVariantMap{{QStringLiteral("tabId"), 4}, {QStringLiteral("audible"), true}},
            QVariantMap{{QStringLiteral("tabId"), 5}, {QStringLiteral("worker"), true}},
            QVariantMap{{QStringLiteral("tabId"), 6}} // eligible idle background tab
        };

        const QVariantList suspended = lc.evaluateTabs(tabs, t40m);
        QCOMPARE(suspended.size(), 1);
        QCOMPARE(suspended.first().toInt(), 6);
        QCOMPARE(lc.tabState(6), QStringLiteral("frozen"));
        QVERIFY(lc.isSuspended(6));
        QCOMPARE(lc.suspendedCount(), 1);
        for (int id = 1; id <= 5; ++id)
            QCOMPARE(lc.tabState(id), QStringLiteral("active"));

        // Touching wakes tab 6 back to active immediately.
        lc.wakeTab(6, t40m + 1000);
        QCOMPARE(lc.tabState(6), QStringLiteral("active"));
        QCOMPARE(lc.suspendedCount(), 0);

        // Manual suspend + removal updates suspendedCount.
        QVERIFY(lc.suspendTab(6));
        QCOMPARE(lc.suspendedCount(), 1);
        lc.removeTab(6);
        QCOMPARE(lc.suspendedCount(), 0);

        // Timeout 0 disables automatic suspension.
        lc.setIdleTimeoutMinutes(0);
        lc.touchTab(9, t0);
        QVERIFY(lc.evaluateTabs({QVariantMap{{QStringLiteral("tabId"), 9}}}, t40m).isEmpty());
        QCOMPARE(lc.tabState(9), QStringLiteral("active"));

        // Reset restores defaults.
        lc.reset();
        QCOMPARE(lc.idleTimeoutMinutes(), 30);
        QVERIFY(changedSpy.size() >= 3);
    }

    void browserSettingsPersistsIdleTabSuspensionAndSearchFindsIt() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        {
            BrowserSettings s(dir.path(), false);
            QCOMPARE(s.idleTabSuspendMinutes(), 30);
            s.setIdleTabSuspendMinutes(60);
            QCOMPARE(s.idleTabSuspendMinutes(), 60);
            s.setIdleTabSuspendMinutes(99999);
            QCOMPARE(s.idleTabSuspendMinutes(), 1440);
            s.setIdleTabSuspendMinutes(15);
        }

        BrowserSettings reloaded(dir.path(), false);
        QCOMPARE(reloaded.idleTabSuspendMinutes(), 15);
        const QVariantList results = reloaded.searchSettings(QStringLiteral("suspend"));
        QVERIFY(!results.isEmpty());
        QCOMPARE(results.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("tab-lifecycle"));

        // Profile accent color validation, persistence, and reset.
        QVERIFY(reloaded.profileAccentColor().isEmpty());
        reloaded.setProfileAccentColor(QStringLiteral("not-a-color"));
        QVERIFY(reloaded.profileAccentColor().isEmpty());
        reloaded.setProfileAccentColor(QStringLiteral("#059669"));
        QCOMPARE(reloaded.profileAccentColor(), QStringLiteral("#059669"));
        BrowserSettings reloadedColor(dir.path(), false);
        QCOMPARE(reloadedColor.profileAccentColor(), QStringLiteral("#059669"));

        reloaded.reset();
        QCOMPARE(reloaded.idleTabSuspendMinutes(), 30);
        QVERIFY(reloaded.profileAccentColor().isEmpty());
    }

    void htmlAndSlideDeckExportsEscapeHtmlStripUnsafeLinksAndRenderSvgChart() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QVariantMap table{
            {QStringLiteral("title"), QStringLiteral("Lenovo <Edu> Deals")},
            {QStringLiteral("columns"), QStringList{QStringLiteral("Model"), QStringLiteral("Price"), QStringLiteral("RAM")}},
            {QStringLiteral("rows"), QVariantList{
                QVariantMap{{QStringLiteral("cells"), QStringList{QStringLiteral("ThinkPad X1 <Gen12>"), QStringLiteral("1299 EUR"), QStringLiteral("32 GB")}},
                            {QStringLiteral("url"), QStringLiteral("https://lenovo.example/x1")}},
                QVariantMap{{QStringLiteral("cells"), QStringList{QStringLiteral("ThinkPad T14s"), QStringLiteral("1099 EUR"), QStringLiteral("32 GB")}},
                            {QStringLiteral("url"), QStringLiteral("javascript:alert(1)")}}
            }}
        };

        const QString body = QStringLiteral(
            "## Top Picks\n"
            "- Best overall: [ThinkPad X1](https://lenovo.example/x1) with <script>bad()</script>\n"
            "- Unsafe link: [Click me](javascript:evil())\n");

        const QString htmlPath = dir.filePath(QStringLiteral("deals.html"));
        QVERIFY(ReportExport::writeHtml(htmlPath, QStringLiteral("Deals <2026>"), body, table, QStringLiteral("Source")));
        QFile htmlFile(htmlPath);
        QVERIFY(htmlFile.open(QIODevice::ReadOnly));
        const QString html = QString::fromUtf8(htmlFile.readAll());
        QVERIFY(html.contains(QStringLiteral("Deals &lt;2026&gt;")));
        QVERIFY(html.contains(QStringLiteral("ThinkPad X1 &lt;Gen12&gt;")));
        QVERIFY(!html.contains(QStringLiteral("<script>bad()</script>")));
        QVERIFY(html.contains(QStringLiteral("https://lenovo.example/x1")));
        QVERIFY(!html.contains(QStringLiteral("href=\"javascript:")));
        QVERIFY(html.contains(QStringLiteral("<svg")));

        const QVariantList slides = ResultTable::buildSlides(QStringLiteral("Deals Deck"), body, table);
        QVERIFY(slides.size() >= 3);
        QCOMPARE(slides.first().toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("title"));
        QCOMPARE(slides.last().toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("table"));

        const QString slidesPath = dir.filePath(QStringLiteral("slides.html"));
        QVERIFY(ReportExport::writeSlidesHtml(slidesPath, QStringLiteral("Deals Deck"), body, table, QStringLiteral("Source")));
        QFile slidesFile(slidesPath);
        QVERIFY(slidesFile.open(QIODevice::ReadOnly));
        const QString slidesHtml = QString::fromUtf8(slidesFile.readAll());
        QVERIFY(slidesHtml.contains(QStringLiteral("class=\"slide active\"")));
        QVERIFY(slidesHtml.contains(QStringLiteral("ArrowRight")));
        QVERIFY(slidesHtml.contains(QStringLiteral("<svg")));

        // Verify Workspace convenience export helpers write files into downloadDirectory.
        Workspace ws(dir.filePath(QStringLiteral("workspace.ini")));
        ws.setDownloadFolder(QUrl::fromLocalFile(dir.path()));
        const QString outHtml = ws.exportReportHtml(QStringLiteral("Summary"), body, table);
        const QString outSlides = ws.exportReportSlides(QStringLiteral("Summary"), body, table);
        QVERIFY(QFileInfo::exists(outHtml));
        QVERIFY(QFileInfo::exists(outSlides));
        QVERIFY(outSlides.endsWith(QStringLiteral(".html")));
    }

    void editedResultTablesPersistInChatHistoryAndReports() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QVariantMap originalTable{
            {QStringLiteral("title"), QStringLiteral("Cooler Prices")},
            {QStringLiteral("columns"), QStringList{QStringLiteral("Model"), QStringLiteral("Price")}},
            {QStringLiteral("rows"), QVariantList{
                QVariantMap{{QStringLiteral("cells"), QStringList{QStringLiteral("Alpha"), QStringLiteral("79")}},
                            {QStringLiteral("url"), QStringLiteral("https://shop.example/alpha")}},
                QVariantMap{{QStringLiteral("cells"), QStringList{QStringLiteral("Beta"), QStringLiteral("99")}},
                            {QStringLiteral("url"), QString()}}
            }}
        };

        const QString chatsPath = dir.filePath(QStringLiteral("chats.ini"));
        QString chatId;
        {
            ChatHistory chats(chatsPath, true);
            chatId = chats.appendExchange({}, QStringLiteral("Compare coolers"), QStringLiteral("Summary"), {}, originalTable);
            QVERIFY(!chatId.isEmpty());

            // Out-of-bounds or invalid table updates are rejected cleanly.
            QVERIFY(!chats.updateTurnTable(chatId, 99, originalTable));
            QVERIFY(!chats.updateTurnTable(chatId, 1, QVariantMap{}));

            QVariantMap updated = originalTable;
            QVariantList rows = updated.value(QStringLiteral("rows")).toList();
            QVariantMap betaRow = rows.at(1).toMap();
            betaRow[QStringLiteral("cells")] = QStringList{QStringLiteral("Beta"), QStringLiteral("105")};
            rows[1] = betaRow;
            updated[QStringLiteral("rows")] = rows;
            QVERIFY(chats.updateTurnTable(chatId, 1, updated));
        }

        ChatHistory reloadedChats(chatsPath, true);
        const QVariantList reloadedTurns = reloadedChats.chat(chatId).value(QStringLiteral("turns")).toList();
        QCOMPARE(reloadedTurns.size(), 2);
        const QVariantList savedRows = reloadedTurns.at(1).toMap().value(QStringLiteral("table")).toMap().value(QStringLiteral("rows")).toList();
        QCOMPARE(savedRows.size(), 2);
        QCOMPARE(savedRows.at(0).toMap().value(QStringLiteral("cells")).toStringList(),
                 (QStringList{QStringLiteral("Alpha"), QStringLiteral("79")}));
        QCOMPARE(savedRows.at(1).toMap().value(QStringLiteral("cells")).toStringList(),
                 (QStringList{QStringLiteral("Beta"), QStringLiteral("105")}));

        // Saved report table edits persist across Workspace reload as well.
        const QString wsPath = dir.filePath(QStringLiteral("workspace.ini"));
        QString reportDate;
        {
            Workspace ws(wsPath);
            ws.saveReport(QStringLiteral("Cooler Report"), QStringLiteral("Comparison body"), chatId, originalTable);
            QCOMPARE(ws.reports().size(), 1);
            reportDate = ws.reports().first().toMap().value(QStringLiteral("date")).toString();
            QVERIFY(!reportDate.isEmpty());

            QVariantMap updated = originalTable;
            QVariantList rows = updated.value(QStringLiteral("rows")).toList();
            QVariantMap alphaRow = rows.at(0).toMap();
            alphaRow[QStringLiteral("cells")] = QStringList{QStringLiteral("Alpha"), QStringLiteral("75")};
            rows[0] = alphaRow;
            updated[QStringLiteral("rows")] = rows;
            QVERIFY(ws.updateReportTable(QStringLiteral("Cooler Report"), reportDate, updated));
            QVERIFY(!ws.updateReportTable(QStringLiteral("Missing Report"), reportDate, updated));
        }

        Workspace reloadedWs(wsPath);
        QCOMPARE(reloadedWs.reports().size(), 1);
        const QVariantList reportRows = reloadedWs.reports().first().toMap().value(QStringLiteral("table")).toMap().value(QStringLiteral("rows")).toList();
        QCOMPARE(reportRows.size(), 2);
        QCOMPARE(reportRows.at(0).toMap().value(QStringLiteral("cells")).toStringList(),
                 (QStringList{QStringLiteral("Alpha"), QStringLiteral("75")}));
        QCOMPARE(reportRows.at(1).toMap().value(QStringLiteral("cells")).toStringList(),
                 (QStringList{QStringLiteral("Beta"), QStringLiteral("99")}));
    }

    void restoredBrowseWorkerControlHandlesAbsentSnapshot() {
        qmlRegisterType<Backend>("Waypoint.Native", 1, 0, "CodexBackend");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath("workspace.ini"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("workspace", &store);

        QQmlComponent shellFixture(&engine);
        shellFixture.setData(QByteArrayLiteral(
            "import QtQuick\n"
            "QtObject {\n"
            "    id: parentShell\n"
            "    property bool privateWindow: false\n"
            "    property int jsCalls: 0\n"
            "    property int pageRevision: 0\n"
            "    property QtObject stubPage: QtObject {\n"
            "        property url url: \"https://example.org/item\"\n"
            "        property bool loading: false\n"
            "        property int loadProgress: 100\n"
            "        property int revision: parentShell.pageRevision\n"
            "        property string failure: \"\"\n"
            "        signal visited()\n"
            "        function runJavaScript(script, world, cb) { parentShell.jsCalls++ }\n"
            "        function stop() {}\n"
            "        function goBack() {}\n"
            "    }\n"
            "    function openTab(url, active, opener, origin, useSignIns) {\n"
            "        stubPage.url = url\n"
            "        return 1\n"
            "    }\n"
            "    function tabPage(id) { return id === 1 ? stubPage : null }\n"
            "}\n"), QUrl());
        QVERIFY2(shellFixture.isReady(), qPrintable(shellFixture.errorString()));

        QQmlComponent workerComponent(&engine, QUrl::fromLocalFile(QFINDTESTDATA("../src/BrowseWorker.qml")));
        QVERIFY2(workerComponent.isReady(), qPrintable(workerComponent.errorString()));

        const QVariantMap assignment{
            {"name", "Shop"}, {"objective", "Check price"}, {"url", "https://example.org/item"}
        };
        const QVariantMap controlCheckpoint{
            {"nextPage", "https://example.org/item"},
            {"interaction", QVariantMap{
                {"kind", "control"},
                {"label", "Click Buy"},
                {"message", "Click Buy"},
                {"page", "https://example.org/item"},
                {"action", QVariantMap{{"kind", "click"}, {"target", 1}}}
            }}
        };

        // 1. Declining a restored control interaction must not fail on absent snapshot.
        {
            QScopedPointer<QObject> shell(shellFixture.create());
            QVERIFY(shell);
            QScopedPointer<QObject> worker(workerComponent.createWithInitialProperties({
                {"shell", QVariant::fromValue(shell.data())},
                {"chatId", "chat-1"},
                {"browserPermissions", store.defaultBrowserPermissions()},
                {"assignment", assignment}
            }));
            QVERIFY2(worker, qPrintable(workerComponent.errorString()));
            QVERIFY(QMetaObject::invokeMethod(worker.data(), "start",
                Q_ARG(QVariant, false), Q_ARG(QVariant, controlCheckpoint)));
            QCOMPARE(worker->property("phase").toString(), QStringLiteral("waiting"));
            QVERIFY(worker->property("snapshot").isNull());

            QVERIFY(QMetaObject::invokeMethod(worker.data(), "respondToControl", Q_ARG(QVariant, false)));
            QCOMPARE(worker->property("phase").toString(), QStringLiteral("loading"));
            const auto steps = worker->property("controlSteps").toStringList();
            QCOMPARE(steps.size(), 1);
            QVERIFY2(steps.first().contains(QStringLiteral("Declined")), qPrintable(steps.first()));
            QVERIFY(QMetaObject::invokeMethod(worker.data(), "stop"));
        }

        // 2. Approving a restored control interaction must not dereference an absent snapshot even if revision matches -1.
        {
            QScopedPointer<QObject> shell(shellFixture.create());
            QVERIFY(shell);
            shell->setProperty("pageRevision", -1);
            QScopedPointer<QObject> worker(workerComponent.createWithInitialProperties({
                {"shell", QVariant::fromValue(shell.data())},
                {"chatId", "chat-1"},
                {"browserPermissions", store.defaultBrowserPermissions()},
                {"assignment", assignment}
            }));
            QVERIFY2(worker, qPrintable(workerComponent.errorString()));
            QVERIFY(QMetaObject::invokeMethod(worker.data(), "start",
                Q_ARG(QVariant, false), Q_ARG(QVariant, controlCheckpoint)));
            QCOMPARE(worker->property("phase").toString(), QStringLiteral("waiting"));

            QVERIFY(QMetaObject::invokeMethod(worker.data(), "respondToControl", Q_ARG(QVariant, true)));
            QCOMPARE(shell->property("jsCalls").toInt(), 0);
            QCOMPARE(worker->property("phase").toString(), QStringLiteral("loading"));
            const auto steps = worker->property("controlSteps").toStringList();
            QCOMPARE(steps.size(), 1);
            QVERIFY2(steps.first().contains(QStringLiteral("The page changed before the action")), qPrintable(steps.first()));
            QVERIFY(QMetaObject::invokeMethod(worker.data(), "stop"));
        }

        // 3. Blocked worker_link permission is still enforced when restored without a snapshot.
        {
            QScopedPointer<QObject> shell(shellFixture.create());
            QVERIFY(shell);
            QVariantMap blockedPerms = store.defaultBrowserPermissions();
            blockedPerms["worker_link"] = "block";
            const QVariantMap linkCheckpoint{
                {"nextPage", "https://example.org/item"},
                {"interaction", QVariantMap{
                    {"kind", "control"},
                    {"label", "Follow Details"},
                    {"message", "Follow Details"},
                    {"page", "https://example.org/item"},
                    {"action", QVariantMap{{"kind", "worker_link"}}},
                    {"link", QVariantMap{{"label", "Details"}, {"url", "https://example.org/details"}, {"citation", "https://example.org/details"}}},
                    {"observation", QVariantMap{{"page", "https://example.org/item"}, {"findings", "Price 99 EUR"}}}
                }}
            };
            QScopedPointer<QObject> worker(workerComponent.createWithInitialProperties({
                {"shell", QVariant::fromValue(shell.data())},
                {"chatId", "chat-1"},
                {"browserPermissions", blockedPerms},
                {"assignment", assignment}
            }));
            QVERIFY2(worker, qPrintable(workerComponent.errorString()));
            QVERIFY(QMetaObject::invokeMethod(worker.data(), "start",
                Q_ARG(QVariant, false), Q_ARG(QVariant, linkCheckpoint)));
            QCOMPARE(worker->property("phase").toString(), QStringLiteral("waiting"));

            QVERIFY(QMetaObject::invokeMethod(worker.data(), "respondToControl", Q_ARG(QVariant, true)));
            QCOMPARE(worker->property("phase").toString(), QStringLiteral("done"));
            const auto steps = worker->property("controlSteps").toStringList();
            QCOMPARE(steps.size(), 1);
            QVERIFY2(steps.first().contains(QStringLiteral("Blocked by browser permissions")), qPrintable(steps.first()));
        }
    }

    void privateWorkspaceIsolatesLibraryData() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("workspace.ini"));

        {
            Workspace regular(path);
            const QUrl page(QStringLiteral("https://example.com/article"));
            regular.visit(page, QStringLiteral("Example Article"));
            regular.toggleBookmark(page, QStringLiteral("Example Bookmark"));
            regular.saveReport(QStringLiteral("Saved Report"), QStringLiteral("Report body"));
            regular.recordRun(QStringLiteral("Saved Run"), QStringLiteral("delegate"),
                              QStringLiteral("finished"), QStringLiteral("Run result"));
            QCOMPARE(regular.history().size(), 1);
            QCOMPARE(regular.bookmarks().size(), 1);
            QCOMPARE(regular.reports().size(), 1);
            QCOMPARE(regular.runs().size(), 1);
        }

        Workspace privateWs(path);
        privateWs.setPrivateMode(true);
        QVERIFY(privateWs.history().isEmpty());
        QVERIFY(privateWs.reports().isEmpty());
        QVERIFY(privateWs.runs().isEmpty());
        QVERIFY(privateWs.bookmarks().isEmpty());
        QVERIFY(privateWs.savedDelegations().isEmpty());
        QVERIFY(!privateWs.isBookmarked(QUrl(QStringLiteral("https://example.com/article"))));

        // Private mutations must not leak into workspace.ini.
        const QUrl privatePage(QStringLiteral("https://private.example.org/secret"));
        privateWs.visit(privatePage, QStringLiteral("Private Page"));
        privateWs.toggleBookmark(privatePage, QStringLiteral("Private Bookmark"));
        privateWs.saveReport(QStringLiteral("Private Report"), QStringLiteral("Secret"));
        privateWs.recordRun(QStringLiteral("Private Run"), QStringLiteral("delegate"),
                            QStringLiteral("finished"), QStringLiteral("Secret run"));
        QVERIFY(privateWs.history().isEmpty());
        QVERIFY(privateWs.reports().isEmpty());
        QVERIFY(privateWs.runs().isEmpty());
        QVERIFY(privateWs.bookmarks().isEmpty());

        Workspace verifyRegular(path);
        QCOMPARE(verifyRegular.history().size(), 1);
        QCOMPARE(verifyRegular.bookmarks().size(), 1);
        QCOMPARE(verifyRegular.reports().size(), 1);
        QCOMPARE(verifyRegular.runs().size(), 1);
    }

    void sidebarCustomizationPersistsAndResets() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        {
            BrowserSettings settings(dir.path(), false);
            QVERIFY(settings.hiddenSidebarItems().isEmpty());
            settings.setSidebarItemHidden(QStringLiteral("meetings"), true);
            settings.setSidebarItemHidden(QStringLiteral("skills"), true);
            settings.setSidebarItemHidden(QStringLiteral("unknown"), true);
            QVERIFY(settings.isSidebarItemHidden(QStringLiteral("meetings")));
            QVERIFY(settings.isSidebarItemHidden(QStringLiteral("skills")));
            QVERIFY(!settings.isSidebarItemHidden(QStringLiteral("chats")));
            QCOMPARE(settings.hiddenSidebarItems(), QStringList({QStringLiteral("meetings"), QStringLiteral("skills")}));
        }

        BrowserSettings reloaded(dir.path(), false);
        QCOMPARE(reloaded.hiddenSidebarItems(), QStringList({QStringLiteral("meetings"), QStringLiteral("skills")}));
        reloaded.reset();
        QVERIFY(reloaded.hiddenSidebarItems().isEmpty());
    }

#ifdef Q_OS_MACOS
    void macMenuBarCreatesMenusAndDispatchesActions() {
        MacMenuBar menuBar;
        menuBar.install();

        const QStringList expectedMenus{
            QStringLiteral("Waypoint"),
            QStringLiteral("File"),
            QStringLiteral("Edit"),
            QStringLiteral("View"),
            QStringLiteral("History"),
            QStringLiteral("Window")
        };
        QCOMPARE(menuBar.topLevelMenuTitles(), expectedMenus);

        const QStringList actions = menuBar.registeredActions();
        const QStringList requiredActions{
            QStringLiteral("settings"),
            QStringLiteral("help"),
            QStringLiteral("newTab"),
            QStringLiteral("newPrivateWindow"),
            QStringLiteral("reopenClosedTab"),
            QStringLiteral("closeTab"),
            QStringLiteral("find"),
            QStringLiteral("focusAddressBar"),
            QStringLiteral("reload"),
            QStringLiteral("toggleSplit"),
            QStringLiteral("toggleCompanion"),
            QStringLiteral("toggleSidebar"),
            QStringLiteral("floatingDashboard"),
            QStringLiteral("back"),
            QStringLiteral("forward"),
            QStringLiteral("universalSearch")
        };
        for (const QString &action : requiredActions)
            QVERIFY2(actions.contains(action), qPrintable(QStringLiteral("Missing action: ") + action));

        QSignalSpy triggered(&menuBar, &MacMenuBar::actionTriggered);
        QVERIFY(menuBar.triggerActionForTest(QStringLiteral("newTab")));
        QVERIFY(menuBar.triggerActionForTest(QStringLiteral("toggleSplit")));
        QVERIFY(menuBar.triggerActionForTest(QStringLiteral("newPrivateWindow")));
        QVERIFY(!menuBar.triggerActionForTest(QStringLiteral("unknownAction")));

        QCOMPARE(triggered.size(), 3);
        QCOMPARE(triggered.at(0).first().toString(), QStringLiteral("newTab"));
        QCOMPARE(triggered.at(1).first().toString(), QStringLiteral("toggleSplit"));
        QCOMPARE(triggered.at(2).first().toString(), QStringLiteral("newPrivateWindow"));
    }
#endif

    void dragToSplitAndMoveTabToNewWindow() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Workspace store(dir.filePath(QStringLiteral("workspace.ini")));
        Theme theme;

        struct DryRunLauncher {
            QList<QStringList> launches;
            bool openWindow(const QString &address, bool privateWindow) {
                const QUrl url(address.trimmed());
                if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
                    || url.host().isEmpty()) {
                    return false;
                }
                QStringList args;
                if (privateWindow)
                    args << QStringLiteral("--private");
                args << url.toString(QUrl::FullyEncoded);
                launches.append(args);
                return true;
            }
        } launcher;

        QQmlEngine engine;
        QQuickWindow window;
        window.resize(760, 120);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("workspace", &store);

        QQmlComponent hostComponent(&engine);
        const QString hostQml = QString(
            "import QtQuick\n"
            "import QtQuick.Controls\n"
            "Item {\n"
            "    id: root\n"
            "    width: 760\n"
            "    height: 60\n"
            "    property int activeIndex: 0\n"
            "    property int activeTabId: tabs.count ? tabs.get(activeIndex).tabId : -1\n"
            "    property string activeOwner: ''\n"
            "    property int splitTabId: -1\n"
            "    property bool companionRunning: false\n"
            "    property bool privateWindow: false\n"
            "    property color color: '#222222'\n"
            "    property color surface: '#181818'\n"
            "    property color edge: '#444444'\n"
            "    property var draggedCalls: []\n"
            "    ListModel {\n"
            "        id: tabs\n"
            "        ListElement { tabId: 1; groupId: -1; heading: 'Alpha'; ownerChat: ''; pinned: false; initialUrl: 'https://example.org/alpha' }\n"
            "        ListElement { tabId: 2; groupId: -1; heading: 'Beta'; ownerChat: ''; pinned: false; initialUrl: 'http://example.test/beta' }\n"
            "    }\n"
            "    function tabIndex(id) {\n"
            "        for (let i = 0; i < tabs.count; i++)\n"
            "            if (tabs.get(i).tabId === id)\n"
            "                return i\n"
            "        return -1\n"
            "    }\n"
            "    function tabGroup(id) { return null }\n"
            "    function tabPreviewInfo(id) {\n"
            "        return { summary: '', capturingScreen: false, capturingMic: false, capturingCamera: false, muted: false, audible: false, suspended: false }\n"
            "    }\n"
            "    function canMoveToChat(id) { return false }\n"
            "    function canSplitTab(id) {\n"
            "        const idx = tabIndex(id)\n"
            "        return idx >= 0 && id !== activeTabId && tabs.count > 1 && tabs.get(idx).ownerChat === activeOwner\n"
            "    }\n"
            "    function splitWithTab(id) {\n"
            "        if (!canSplitTab(id))\n"
            "            return false\n"
            "        splitTabId = id\n"
            "        return true\n"
            "    }\n"
            "    function dragTabTo(tabId, targetId, after) {\n"
            "        draggedCalls = draggedCalls.concat([{ tabId, targetId, after }])\n"
            "    }\n"
            "    function selectIndex(idx) { activeIndex = idx }\n"
            "    function closeTab(idx) {\n"
            "        if (tabs.count === 1)\n"
            "            tabs.append({ tabId: 99, groupId: -1, heading: '', ownerChat: '', pinned: false, initialUrl: '' })\n"
            "        tabs.remove(idx)\n"
            "        if (activeIndex >= tabs.count)\n"
            "            activeIndex = Math.max(0, tabs.count - 1)\n"
            "    }\n"
            "    function tabWebUrl(id) {\n"
            "        const idx = tabIndex(id)\n"
            "        if (idx < 0)\n"
            "            return ''\n"
            "        const raw = String(tabs.get(idx).initialUrl || '')\n"
            "        return workspace.isWebUrl(raw) ? raw : ''\n"
            "    }\n"
            "    function addTestTab(id, url) {\n"
            "        tabs.append({ tabId: id, groupId: -1, heading: 'Test', ownerChat: '', pinned: false, initialUrl: url })\n"
            "    }\n"
            "    function tabCount() { return tabs.count }\n"
            "    TabStrip {\n"
            "        id: strip\n"
            "        objectName: 'tabStrip'\n"
            "        x: 0; y: 0; width: 640; height: 48\n"
            "        shell: root\n"
            "        model: tabs\n"
            "        splitTarget: splitTargetButton\n"
            "    }\n"
            "    ToolButton {\n"
            "        id: splitTargetButton\n"
            "        objectName: 'splitTargetButton'\n"
            "        x: 650; y: 6; width: 90; height: 36\n"
            "        text: 'Split'\n"
            "    }\n"
            "}\n");
        hostComponent.setData(hostQml.toUtf8(), QUrl::fromLocalFile(QFINDTESTDATA("../src/Main.qml")));

        QVERIFY2(hostComponent.isReady(), qPrintable(hostComponent.errorString()));
        const QScopedPointer<QObject> hostObj(hostComponent.create());
        QVERIFY2(hostObj, qPrintable(hostComponent.errorString()));
        auto *host = qobject_cast<QQuickItem *>(hostObj.data());
        QVERIFY(host);
        host->setParentItem(window.contentItem());
        window.show();

        auto *strip = host->findChild<QQuickItem *>("tabStrip");
        auto *splitBtn = host->findChild<QQuickItem *>("splitTargetButton");
        QVERIFY(strip && splitBtn);

        // 1. Drag non-active tab (tab 2) onto splitTargetButton -> splits with tab 2.
        strip->setProperty("draggingTab", 2);
        const QPointF splitBtnCenter = splitBtn->mapToScene(QPointF(splitBtn->width() / 2, splitBtn->height() / 2));
        QVERIFY(QMetaObject::invokeMethod(strip, "updateDrag", Q_ARG(QVariant, splitBtnCenter)));
        QVERIFY(strip->property("dropTarget").toMap().value("split").toBool());
        QVERIFY(QMetaObject::invokeMethod(strip, "finishDrag"));
        QCOMPARE(host->property("splitTabId").toInt(), 2);

        // 2. Drag non-active tab (tab 2) onto the right edge of TabStrip -> also splits with tab 2.
        host->setProperty("splitTabId", -1);
        strip->setProperty("draggingTab", 2);
        const QPointF rightEdge = strip->mapToScene(QPointF(strip->width() - 10, strip->height() / 2));
        QVERIFY(QMetaObject::invokeMethod(strip, "updateDrag", Q_ARG(QVariant, rightEdge)));
        QVERIFY(strip->property("dropTarget").toMap().value("split").toBool());
        QVERIFY(QMetaObject::invokeMethod(strip, "finishDrag"));
        QCOMPARE(host->property("splitTabId").toInt(), 2);

        // 3. Dragging the active tab (tab 1) onto splitTargetButton does NOT split with itself.
        host->setProperty("splitTabId", -1);
        strip->setProperty("draggingTab", 1);
        QVERIFY(QMetaObject::invokeMethod(strip, "updateDrag", Q_ARG(QVariant, splitBtnCenter)));
        QVERIFY(!strip->property("dropTarget").toMap().value("split").toBool());
        QVERIFY(QMetaObject::invokeMethod(strip, "finishDrag"));
        QCOMPARE(host->property("splitTabId").toInt(), -1);

        // 4. Move-tab-to-new-window validation: http/https accepted, --private preserved, non-web rejected.
        auto moveTab = [&](int tabId, bool isPrivate) -> bool {
            QVariant urlVar;
            if (!QMetaObject::invokeMethod(host, "tabWebUrl", Q_RETURN_ARG(QVariant, urlVar), Q_ARG(QVariant, tabId)))
                return false;
            const QString url = urlVar.toString();
            if (url.isEmpty() || !launcher.openWindow(url, isPrivate))
                return false;
            QVariant idxVar;
            QMetaObject::invokeMethod(host, "tabIndex", Q_RETURN_ARG(QVariant, idxVar), Q_ARG(QVariant, tabId));
            QMetaObject::invokeMethod(host, "closeTab", Q_ARG(QVariant, idxVar.toInt()));
            return true;
        };

        // Reject non-web URLs cleanly.
        QVERIFY(QMetaObject::invokeMethod(host, "addTestTab", Q_ARG(QVariant, 3), Q_ARG(QVariant, QStringLiteral("file:///tmp/secret.txt"))));
        QVERIFY(QMetaObject::invokeMethod(host, "addTestTab", Q_ARG(QVariant, 4), Q_ARG(QVariant, QStringLiteral("javascript:alert(1)"))));
        QVERIFY(QMetaObject::invokeMethod(host, "addTestTab", Q_ARG(QVariant, 5), Q_ARG(QVariant, QStringLiteral("waypoint://settings"))));
        QVERIFY(!moveTab(3, false));
        QVERIFY(!moveTab(4, false));
        QVERIFY(!moveTab(5, true));
        QVERIFY(launcher.launches.isEmpty());

        // Accept https in regular window.
        QVERIFY(moveTab(1, false));
        QCOMPARE(launcher.launches.size(), 1);
        QCOMPARE(launcher.launches.last(), QStringList({QStringLiteral("https://example.org/alpha")}));

        // Accept http in private window and preserve --private.
        QVERIFY(moveTab(2, true));
        QCOMPARE(launcher.launches.size(), 2);
        QCOMPARE(launcher.launches.last(), QStringList({QStringLiteral("--private"), QStringLiteral("http://example.test/beta")}));

        // Direct launcher validation also rejects non-web URLs even if called directly.
        QVERIFY(!launcher.openWindow(QStringLiteral("file:///etc/hosts"), false));
        QVERIFY(!launcher.openWindow(QStringLiteral("https:///missing-host"), true));
        QVERIFY(!launcher.openWindow(QString(), true));
        QCOMPARE(launcher.launches.size(), 2);
    }
};

QTEST_MAIN(BrowserPolishTests)
#include "browser_polish_tests.moc"
