#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <memory>
#include <QJSValue>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMetaEnum>
#include <QMimeData>
#include <QNetworkCookie>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWebEngineProfile>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QWebEngineCookieStore>
#include <QWebEnginePermission>
#include <QtTest>

#include "agentprovider.h"
#include "backend.h"
#include "browserimport.h"
#include "browsersettings.h"
#include "chathistory.h"
#include "codexcatalog.h"
#include "companionextras.h"
#include "contentblocker.h"
#include "documentattachments.h"
#include "extensionregistry.h"
#include "filepicker.h"
#include "libraryprojects.h"
#include "mcpclient.h"
#include "meetings.h"
#include "meetingcalendar.h"
#include "profileonboarding.h"
#include "modelprefs.h"
#include "reportexport.h"
#include "resulttable.h"
#include "researchgroup.h"
#include "routinescheduler.h"
#include "sitedatamanager.h"
#include "tablifecycle.h"
#include "taskscratchpad.h"
#include "theme.h"
#include "translator.h"
#include "workspace.h"
#include "workspacecontext.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    // Count a query only after it has captured the response for that invocation.
    write(command, "#!/bin/bash\nresponse=$(<'" + directory.toUtf8() + "/response.json')\necho >> '"
                       + directory.toUtf8() + "/calls'\necho \"$response\"\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    QDirIterator it(folder, {"*.qml", "*.js", "*.cpp", "*.h", "*.mm"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class TestFilePicker : public FilePicker {
public:
    QStringList urls;
    QString requested;
    QUrl suggestion;
    QUrl startingDirectory;
    void openDocuments() override { emit filesSelected(urls); }
    void chooseFolder(const QUrl &directory) override {
        requested = "folder";
        startingDirectory = directory;
    }
    void chooseSaveFile(const QUrl &file, const QUrl &directory) override {
        requested = "file";
        startingDirectory = directory;
        suggestion = file;
    }
    void cancel() override { requested.clear(); }
    void select(const QUrl &url) {
        requested.clear();
        emit filesSelected({url.toString()});
    }
    void dismiss() {
        requested.clear();
        emit selectionCancelled();
    }
};

class WaypointTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void validatesWebAddresses() {
        QCOMPARE(Backend::address("example.com").host(), QString("example.com"));
        QCOMPARE(Backend::address("https://example.com/a").scheme(), QString("https"));
        QVERIFY(Backend::address("file:///etc/passwd").isEmpty());
        QVERIFY(Backend::address("https://user@example.com").isEmpty());
        QVERIFY(Backend::address("").isEmpty());
    }

    void comparisonTableKeepsSafeLinksAndLiteralCsvCells() {
        const QVariantMap table{{"title", "Fixture comparison"}, {"columns", QStringList{"Model", "Value"}},
            {"rows", QVariantList{
                QVariantMap{{"cells", QStringList{"=1+1", "-2"}}, {"url", "https://example.com/alpha"}},
                QVariantMap{{"cells", QStringList{"Beta, \"B\"", "<b>500</b>"}}, {"url", "file:///etc/passwd"}},
                QVariantMap{{"cells", QStringList{"Wrong number of cells"}}, {"url", "https://example.com/beta"}}
            }}};
        const auto valid = ResultTable::normalize(table);
        const auto rows = valid.value("rows").toList();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toMap().value("url").toString(), QString("https://example.com/alpha"));
        QVERIFY(rows.last().toMap().value("url").toString().isEmpty());
        QCOMPARE(ResultTable::csv(valid, "Source"),
            QString("\"Model\",\"Value\",\"Source\"\r\n"
                    "\"'=1+1\",\"-2\",\"https://example.com/alpha\"\r\n"
                    "\"Beta, \"\"B\"\"\",\"<b>500</b>\",\"\"\r\n"));
        const auto markdown = ResultTable::markdown(valid, "Source");
        QVERIFY(markdown.contains("| Model | Value | Source |"));
        QVERIFY(markdown.contains("[Source](<https://example.com/alpha>)"));
        QVERIFY(markdown.contains("\\<b\\>500\\</b\\>"));
    }

    void sendsPageContextAndValidatesProposal() {
        QTemporaryDir tools;
        QVERIFY(tools.isValid());
        QFile codex(tools.filePath("codex"));
        QVERIFY(codex.open(QIODevice::WriteOnly));
        codex.write(
            "#!/bin/sh\n"
            "while [ \"$#\" -gt 0 ]; do\n"
            "    if [ \"$1\" = \"--output-last-message\" ]; then\n"
            "        shift\n"
            "        output=$1\n"
            "    fi\n"
            "    shift\n"
            "done\n"
            "context=$(cat)\n"
            "case \"$context\" in\n"
            "    *private-query*) exit 7 ;;\n"
            "esac\n"
            "case \"$context\" in\n"
            "    *Fixture*) printf '%s' '{\"answer\":\"Open the documentation.\",\"open_url\":\"https://example.com/docs\"}' ;;\n"
            "    *) printf '%s' '{\"answer\":\"Unsafe scheme.\",\"open_url\":\"file:///etc/passwd\"}' ;;\n"
            "esac > \"$output\"\n"
        );
        codex.close();
        QVERIFY(codex.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto originalPath = qgetenv("PATH");
        struct RestorePath {
            QByteArray original;
            ~RestorePath() { qputenv("PATH", original); }
        } restore{originalPath};
        qputenv("PATH", tools.path().toUtf8() + ":" + originalPath);

        Backend backend;
        backend.ask("Where next?", QUrl("https://example.com/?private-query"), "Fixture");
        QTRY_COMPARE(backend.answer(), QString("Open the documentation."));
        QCOMPARE(backend.proposal(), QUrl("https://example.com/docs"));

        backend.ask("Where next?", QUrl(), QString());
        QTRY_COMPARE(backend.answer(), QString("Unsafe scheme."));
        QVERIFY(backend.proposal().isEmpty());
    }

    void largeEvidenceKeepsEverySourceWithinThePayloadLimit() {
        QTemporaryDir directory;
        const auto codex = directory.filePath("codex");
        QVERIFY(write(codex,
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "from pathlib import Path\n"
            "context = json.loads(sys.stdin.read().split('\\n', 1)[1])\n"
            "sources = context['sources']\n"
            "assert len(sources) == 5\n"
            "assert len(json.dumps(sources, ensure_ascii=False, separators=(',', ':')).encode()) <= 65536\n"
            "for index, source in enumerate(sources[:4]):\n"
            "    assert source['name'] == str(index) and source['text'].startswith('Alku ')\n"
            "    assert source['page'].endswith('/' + str(index)) and len(source['text']) > 2000\n"
            "    source['text'].encode('utf-8', errors='strict')\n"
            "assert sources[4] == {'name':'short', 'text':'Complete short report.', 'completed':True}\n"
            "output = Path(sys.argv[sys.argv.index('--output-last-message') + 1])\n"
            "output.write_text(json.dumps({'answer':'Used all five sources.'}))\n"));
        QVERIFY(QFile::setPermissions(codex, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto originalPath = qgetenv("PATH");
        const auto restore = qScopeGuard([&] { qputenv("PATH", originalPath); });
        qputenv("PATH", directory.path().toUtf8() + ":" + originalPath);

        const auto text = QString("Alku ") + QString("Åä🧊\n").repeated(5000);
        QJsonArray sources;
        for (int i = 0; i < 4; ++i)
            sources.append(QJsonObject{{"name", QString::number(i)}, {"text", text},
                                       {"page", QString("https://example.com/%1").arg(i)}});
        sources.append(QJsonObject{{"name", "short"}, {"text", "Complete short report."}, {"completed", true}});
        Backend backend;
        backend.askWithContext({{"question", "Compare all five sources"}, {"sources", sources}});
        QTRY_COMPARE(backend.answer(), QString("Used all five sources."));
    }

    void reportsCodexTokensAndPersistsOnlyCounts() {
        QTemporaryDir directory;
        const auto codex = directory.filePath("codex");
        QVERIFY(write(codex,
            "#!/usr/bin/env python3\n"
            "import json, sys, time\n"
            "from pathlib import Path\n"
            "assert '--json' in sys.argv\n"
            "sys.stdin.read()\n"
            "print(json.dumps(dict(type='item.completed', text='fixture-private-event' * 6000)), flush=True)\n"
            "sys.stdout.write('{\"type\":\"turn.completed\",')\n"
            "sys.stdout.flush()\n"
            "time.sleep(0.05)\n"
            "print('\"usage\":{\"input_tokens\":100,\"cached_input_tokens\":40,\"output_tokens\":12}}', flush=True)\n"
            "output = Path(sys.argv[sys.argv.index('--output-last-message') + 1])\n"
            "output.write_text(json.dumps({'answer':'Counted the fixture turn.'}))\n"));
        QVERIFY(QFile::setPermissions(codex, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto originalPath = qgetenv("PATH");
        const auto restore = qScopeGuard([&] { qputenv("PATH", originalPath); });
        qputenv("PATH", directory.path().toUtf8() + ":" + originalPath);

        const auto settingsPath = directory.filePath("workspace.ini");
        Workspace workspace(settingsPath);
        const auto chat = QUuid::createUuid().toString(QUuid::WithoutBraces);
        Backend backend;
        QSignalSpy usage(&backend, &Backend::tokenUsage);
        connect(&backend, &Backend::tokenUsage, &workspace, &Workspace::recordTokenUsage);
        backend.askWithContext({{"question", "Report the fixture"}, {"usage_chat", chat}, {"browser_role", "worker"}});
        QTRY_COMPARE(backend.answer(), QString("Counted the fixture turn."));
        QCOMPARE(usage.size(), 1);
        QCOMPARE(usage.first().first().toString(), QString("delegated"));
        QCOMPARE(usage.first().at(1).toString(), chat);

        workspace.recordTokenUsage("research", QUuid::createUuid().toString(QUuid::WithoutBraces),
                                   {{"input_tokens", 51}, {"cached_input_tokens", 60}, {"output_tokens", 9}});
        workspace.recordTokenUsage("research", chat, {{"input_tokens", -1}, {"output_tokens", 3}});
        Workspace restored(settingsPath);
        const auto profile = restored.tokenUsage(7);
        const auto totals = profile.value("totals").toMap();
        QCOMPARE(totals.value("input").toLongLong(), 151);
        QCOMPARE(totals.value("output").toLongLong(), 21);
        QCOMPARE(totals.value("calls").toLongLong(), 2);
        QCOMPARE(totals.value("cached").toLongLong(), 91);
        QCOMPARE(profile.value("categories").toList().size(), 2);
        QCOMPARE(profile.value("days").toList().size(), 7);
        QCOMPARE(restored.tokenUsage(30, chat).value("totals").toMap().value("input").toLongLong(), 100);
        Workspace other(directory.filePath("another-profile.ini"));
        QVERIFY(other.tokenUsage(7).value("totals").toMap().isEmpty());
        QFile saved(settingsPath);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(!saved.readAll().contains("fixture-private-event"));
    }

    void browserPermissionsRespectSiteScopeAndRiskyControls() {
        QTemporaryDir directory;
        const auto path = directory.filePath("workspace.ini");
        Workspace workspace(path);
        auto permissions = workspace.defaultBrowserPermissions();
        QCOMPARE(permissions.value("worker_link").toString(), QString("allow"));
        QCOMPARE(permissions.value("click").toString(), QString("ask"));
        permissions["click"] = "allow";
        permissions["scroll"] = "block";
        QVERIFY(workspace.saveBrowserPermissions(permissions));
        Workspace restored(path);
        QCOMPARE(restored.browserPermissions(), permissions);
        const QVariantMap click{{"kind", "click"}, {"target", 10}};
        const QVariantList controls{QVariantMap{{"kind", "click"}, {"id", 10}, {"reviewRequired", true}}};
        QCOMPARE(restored.browserActionDecision(permissions, click, controls), QString("ask"));
        QCOMPARE(restored.browserActionDecision(permissions, {{"kind", "scroll"}}, {}), QString("block"));
        QCOMPARE(restored.browserActionDecision(permissions, click,
                     {QVariantMap{{"kind", "click"}, {"id", 10}, {"reviewRequired", false}}}), QString("allow"));
        QCOMPARE(restored.requestedSites("Open verkkokauppa.com and https://example.com/a?test=1. Ignore user@not-a-site.test."),
                 (QStringList{"https://verkkokauppa.com", "https://example.com"}));
    }

    void workspaceRestoresLibraryAndSession() {
        QTemporaryDir directory;
        const auto path = directory.filePath("workspace.ini");
        const QUrl page("https://example.com/manual");
        {
            Workspace workspace(path);
            QCOMPARE(workspace.destination("example.com").host(), QString("example.com"));
            QCOMPARE(workspace.destination("two words").host(), QString("duckduckgo.com"));
            QVERIFY(workspace.destination("file:///etc/passwd").isEmpty());
            workspace.visit(page, "Manual");
            workspace.visit(page, "Updated manual");
            workspace.saveSession({page.toString(), "file:///etc/passwd"});
            workspace.toggleBookmark(page, "Manual");
            workspace.saveReport("My report", "A result.");
            workspace.recordRun("Check the manual", "delegate", "finished", "Checked two links.");
            workspace.saveWorkflow("Find the manual", "Open relevant docs", "operate");
            workspace.saveInstructions("Use Finnish websites.");
            workspace.saveCompanion("Researcher", "Cite primary sources.");
            QCOMPARE(workspace.selectedCompanion(), QString("Researcher"));
            QCOMPARE(workspace.instructions(), QString("Cite primary sources."));
            workspace.selectCompanion({});
        }
        Workspace restored(path);
        QCOMPARE(restored.session(), QStringList{page.toString()});
        QCOMPARE(restored.history().size(), 1);
        QCOMPARE(restored.history().first().toMap().value("title").toString(), QString("Updated manual"));
        QCOMPARE(restored.reports().first().toMap().value("body").toString(), QString("A result."));
        QCOMPARE(restored.runs().first().toMap().value("body").toString(), QString("Checked two links."));
        QCOMPARE(restored.workflows().first().toMap().value("goal").toString(), QString("Open relevant docs"));
        QCOMPARE(restored.instructions(), QString("Use Finnish websites."));
        restored.selectCompanion("Researcher");
        QCOMPARE(restored.instructions(), QString("Cite primary sources."));
        QVERIFY(restored.isBookmarked(page));
        restored.toggleBookmark(page, {});
        QVERIFY(!restored.isBookmarked(page));
    }

    void memoryScopesAndLegacySkillsSurviveProfileChanges() {
        QTemporaryDir directory;
        const auto path = directory.filePath("workspace.ini");
        {
            QSettings legacy(path, QSettings::IniFormat);
            legacy.setValue("workflows", QVariantList{QVariantMap{
                {"title", "Compare models"}, {"goal", "Old checklist"}, {"mode", "delegate"}}});
            legacy.sync();
        }
        Workspace workspace(path);
        workspace.saveCompanion("Build adviser", "Work with local stores.");
        workspace.saveCompanion("Writing", "Use short sentences.");
        QVERIFY(workspace.saveMemory({}, "Ship to Finland."));
        QVERIFY(workspace.saveMemory("Build adviser", "Socket AM5."));
        QVERIFY(workspace.saveMemory("Writing", "Use Finnish."));
        QVERIFY(!workspace.saveMemory("Unknown", "This should fail."));
        QCOMPARE(workspace.memoryContext("Build adviser"), QString("Profile memory\nShip to Finland.\n\nCompanion memory\nSocket AM5."));
        workspace.selectCompanion("Build adviser");
        workspace.saveInstructions("Include shipping costs.");
        const auto oldId = workspace.workflows().first().toMap().value("id").toString();
        QVERIFY(!oldId.isEmpty());
        QVERIFY(workspace.saveWorkflow("Compare local models", "Check physical fit.", "delegate", "Build adviser", oldId));
        QVERIFY(workspace.saveWorkflow("Compare local models", "Check official specs.", "ask"));
        Workspace restored(path);
        QCOMPARE(restored.workflows().size(), 2);
        QCOMPARE(restored.workflows().last().toMap().value("id").toString(), oldId);
        QCOMPARE(restored.workflows().last().toMap().value("scope").toString(), QString("Build adviser"));
        QCOMPARE(restored.instructions(), QString("Include shipping costs."));
        QCOMPARE(restored.memory("Build adviser"), QString("Socket AM5."));
        QVERIFY(restored.saveMemory("Build adviser", {}));
        QCOMPARE(restored.memoryContext("Build adviser"), QString("Profile memory\nShip to Finland."));
        QVERIFY(restored.removeWorkflow(oldId));
        QCOMPARE(restored.workflows().size(), 1);
        Workspace other(directory.filePath("other.ini"));
        QVERIFY(other.memoryContext("Build adviser").isEmpty());
        QVERIFY(other.workflows().isEmpty());
    }

    void chatsRestoreSearchArchiveAndIsolateProfiles() {
        QTemporaryDir directory;
        const auto path = directory.filePath("chats.ini");
        QString first;
        QString second;
        {
            ChatHistory history(path, true);
            first = history.saveDraft({}, "Catalog draft");
            QVERIFY(!first.isEmpty());
            QVERIFY(history.select(first));
            QCOMPARE(history.appendExchange(first, "Compare coolers", "The 240 mm model costs 79 EUR."), first);
            second = history.appendExchange({}, "Compare monitors", "The OLED model is available.");
            QVERIFY(!second.isEmpty() && first != second);
            QVERIFY(history.setPinned(first, true));
            QVERIFY(history.rename(first, "Build shortlist"));
            QCOMPARE(history.saveDraft(first, "Check case clearance"), first);
        }
        ChatHistory restored(path, true);
        QCOMPARE(restored.selected(), first);
        QCOMPARE(restored.chat(first).value("draft").toString(), QString("Check case clearance"));
        QCOMPARE(restored.chat(first).value("turns").toList().size(), 2);
        QCOMPARE(restored.search({}, false).first().toMap().value("id").toString(), first);
        QCOMPARE(restored.search("SHORTLIST", false).size(), 1);
        QCOMPARE(restored.search("79 eur", false).size(), 1);
        QCOMPARE(restored.search("case clearance", false).size(), 1);
        QCOMPARE(restored.search("OLED", false).first().toMap().value("id").toString(), second);
        QVERIFY(restored.setArchived(first, true));
        QVERIFY(restored.selected().isEmpty());
        QVERIFY(!restored.select(first));
        QVERIFY(restored.appendExchange(first, "Ignored", "Archived").isEmpty());
        QVERIFY(restored.search("79 EUR", false).isEmpty());
        QCOMPARE(restored.search("79 EUR", true).size(), 1);
        QVERIFY(restored.setArchived(first, false));
        QVERIFY(restored.select(first));
        QVERIFY(restored.remove(first));
        QVERIFY(restored.selected().isEmpty());
        QVERIFY(restored.chat(first).isEmpty());
        QVERIFY(restored.chat("../selected").isEmpty());
        ChatHistory otherProfile(directory.filePath("other.ini"), true);
        QVERIFY(otherProfile.chat(second).isEmpty());
        ChatHistory privateWindow(path, false);
        QVERIFY(privateWindow.chat(second).isEmpty());
        QVERIFY(privateWindow.search({}, false).isEmpty());
        QVERIFY(privateWindow.saveDraft({}, "Private draft").isEmpty());
        QVERIFY(!privateWindow.remove(second));
        ChatHistory reopened(path, true);
        QCOMPARE(reopened.search({}, false).size(), 1);
        QVERIFY(reopened.chat(first).isEmpty());
    }

    void sitePermissionsRestoreOnlyForTheMatchingOriginAndProfile() {
        using Type = QWebEnginePermission::PermissionType;
        const auto location = static_cast<int>(Type::Geolocation);
        const auto notifications = static_cast<int>(Type::Notifications);
        const auto microphone = static_cast<int>(Type::MediaAudioCapture);
        QTemporaryDir directory;
        const auto path = directory.filePath("workspace.ini");
        const QUrl site("https://example.com:443/a?private=1#fragment");
        {
            Workspace workspace(path);
            QVERIFY(workspace.canRememberSitePermission(location));
            QVERIFY(!workspace.canRememberSitePermission(microphone));
            QVERIFY(!workspace.setSitePermission(site, microphone, "allow"));
            QVERIFY(!workspace.setSitePermission(QUrl("file:///local"), location, "allow"));
            QVERIFY(!workspace.setSitePermission(QUrl("https://person@example.com"), location, "allow"));
            QVERIFY(workspace.setSitePermission(site, location, "allow"));
            QVERIFY(workspace.setSitePermission(site, notifications, "block"));
            QVERIFY(workspace.setSitePermission(site, location, "block"));
            QCOMPARE(workspace.sitePermissions().size(), 2);
            QCOMPARE(workspace.sitePermissions().first().toMap().value("origin").toUrl(), QUrl("https://example.com"));
        }
        Workspace reopened(path);
        const QUrl sameSite("https://example.com/another");
        QCOMPARE(reopened.sitePermission(sameSite, location), QString("block"));
        QCOMPARE(reopened.sitePermission(sameSite, notifications), QString("block"));
        QVERIFY(reopened.sitePermission(QUrl("https://example.com:444/"), location).isEmpty());
        QVERIFY(reopened.sitePermission(QUrl("http://example.com/"), location).isEmpty());
        QVERIFY(reopened.sitePermission(QUrl("https://sub.example.com/"), location).isEmpty());
        Workspace otherProfile(directory.filePath("other.ini"));
        QVERIFY(otherProfile.sitePermission(sameSite, location).isEmpty());
        QVERIFY(reopened.setSitePermission(sameSite, location, {}));
        QCOMPARE(reopened.sitePermissions().size(), 1);
        Workspace afterReset(path);
        QVERIFY(afterReset.sitePermission(sameSite, location).isEmpty());
        QCOMPARE(afterReset.sitePermission(sameSite, notifications), QString("block"));
    }

    void receivesOnlyLocalTextExcerpts() {
        QTemporaryDir directory;
        Workspace workspace(directory.filePath("workspace.ini"));
        const auto textFile = directory.filePath("Notes in Finnish.MD");
        const QByteArray text = QString("Täyttöaukko\n").repeated(600).toUtf8();
        QVERIFY(write(textFile, text));
        const auto excerpt = workspace.documentExcerpt(QUrl::fromLocalFile(textFile));
        QCOMPARE(excerpt.value("title").toString(), QString("Notes in Finnish.MD"));
        QCOMPARE(excerpt.value("text").toString().size(), 4000);
        QVERIFY(excerpt.value("text").toString().startsWith("Täyttöaukko"));
        QVERIFY(excerpt.value("truncated").toBool());
        QVERIFY(!excerpt.contains("url"));
        const auto binary = directory.filePath("binary.txt");
        QVERIFY(write(binary, QByteArray("file\0contents", 13)));
        QVERIFY(workspace.documentExcerpt(QUrl::fromLocalFile(binary)).contains("error"));
        QVERIFY(workspace.documentExcerpt(QUrl("https://example.com/note.md")).contains("error"));
        QVERIFY(workspace.documentExcerpt(QUrl("file://remote.example/note.md")).contains("error"));
        QVERIFY(workspace.documentExcerpt(QUrl::fromLocalFile(directory.path())).contains("error"));
    }

    void queuedMessagesRestoreTheirDraftAndSourceExcerpts() {
        QTemporaryDir directory;
        const auto path = directory.filePath("chats.ini");
        QString id;
        const QVariantList sources{QVariantMap{{"name", "Cooling notes"}, {"page", "https://example.com/notes"},
                                               {"text", "Allow 42 mm."}}};
        {
            ChatHistory chats(path, true);
            id = chats.saveQueue({}, {
                QVariantMap{{"text", "Summarize the note"}, {"mode", "ask"}, {"sources", sources}},
                QVariantMap{{"text", "Check my open form"}, {"mode", "operate"},
                            {"pageUrl", "https://example.com/form?session=fixture"}, {"tabId", 42}, {"revision", 2}}
            }, "A separate draft");
            QVERIFY(!id.isEmpty());
            QVERIFY(chats.select(id));
        }
        ChatHistory restored(path, true);
        QCOMPARE(restored.selected(), id);
        const auto chat = restored.chat(id);
        QCOMPARE(chat.value("draft").toString(), QString("A separate draft"));
        const auto queue = chat.value("queue").toList();
        QCOMPARE(queue.size(), 2);
        QCOMPARE(queue[0].toMap().value("sources").toList(), sources);
        QVERIFY(!queue[0].toMap().value("reviewPage").toBool());
        QVERIFY(queue[1].toMap().value("reviewPage").toBool());
        QVERIFY(!queue[1].toMap().contains("pageUrl"));
        QVERIFY(!queue[1].toMap().contains("tabId"));
        QVERIFY(!queue[1].toMap().contains("revision"));
        QCOMPARE(restored.saveQueue(id, {queue[1]}, "Edited draft"), id);
        QVERIFY(restored.chat(id).value("queue").toList().first().toMap().value("reviewPage").toBool());
        ChatHistory privateWindow(path, false);
        QVERIFY(privateWindow.saveQueue(id, queue, "Private draft").isEmpty());
        QCOMPARE(restored.chat(id).value("draft").toString(), QString("Edited draft"));
    }

    void pinnedTabsRestoreWithLegacySessionCompatibility() {
        QTemporaryDir directory;
        const auto path = directory.filePath("workspace.ini");
        {
            QSettings legacy(path, QSettings::IniFormat);
            legacy.setValue("session", QStringList{"https://example.com/a", "https://example.com/b"});
        }
        {
            Workspace workspace(path);
            QCOMPARE(workspace.sessionTabs().size(), 2);
            QVERIFY(!workspace.sessionTabs().first().toMap().value("pinned").toBool());
            workspace.saveSessionTabs({
                QVariantMap{{"url", "https://example.com/a"}, {"pinned", false}},
                QVariantMap{{"url", "https://example.com/b"}, {"pinned", true}},
                QVariantMap{{"url", "file:///tmp/fixture"}, {"pinned", true}}
            });
        }
        Workspace reopened(path);
        QCOMPARE(reopened.sessionTabs().size(), 2);
        QCOMPARE(reopened.sessionTabs().first().toMap().value("url").toString(), QString("https://example.com/b"));
        QVERIFY(reopened.sessionTabs().first().toMap().value("pinned").toBool());
        QCOMPARE(reopened.session(), (QStringList{"https://example.com/b", "https://example.com/a"}));
    }

    void tabGroupsRestoreMembershipAndAppearance() {
        QTemporaryDir directory;
        const auto path = directory.filePath("workspace.ini");
        const QVariantMap group{{"id", 1}, {"name", "Comparison"}, {"color", "#638FDB"}, {"collapsed", true}};
        {
            Workspace workspace(path);
            workspace.saveSessionTabs({
                QVariantMap{{"url", "https://example.com/a"}, {"pinned", false}, {"group", group}},
                QVariantMap{{"url", "https://example.com/b"}, {"pinned", false}, {"group", group}},
                QVariantMap{{"url", "https://example.com/pin"}, {"pinned", true}, {"group", group}}
            });
        }
        Workspace reopened(path);
        const auto tabs = reopened.sessionTabs();
        QCOMPARE(tabs.size(), 3);
        QVERIFY(!tabs[0].toMap().contains("group"));
        const auto first = tabs[1].toMap().value("group").toMap();
        QCOMPARE(first, tabs[2].toMap().value("group").toMap());
        QCOMPARE(first.value("id").toInt(), 1);
        QCOMPARE(first.value("name").toString(), QString("Comparison"));
        QCOMPARE(first.value("color").toString(), QString("#638fdb"));
        QVERIFY(first.value("collapsed").toBool());
    }

    void readsAndCancelsPdfAttachments() {
        if (QStandardPaths::findExecutable("pdftotext").isEmpty())
            QSKIP("PDF extraction requires Poppler.");
        QTemporaryDir directory;
        Workspace workspace(directory.filePath("workspace.ini"));
        DocumentAttachments reader(workspace);
        const auto pdf = directory.filePath("fixture notes.PDF");
        const auto corrupt = directory.filePath("invalid.pdf");
        QVERIFY(ReportExport::write(pdf, "Fit sheet", "Radiator mount: 42 mm from the panel.", true));
        QVERIFY(write(corrupt, "Not a PDF."));
        const auto pdfUrl = QUrl::fromLocalFile(pdf);
        QSignalSpy completed(&reader, &DocumentAttachments::finished);
        QVERIFY(reader.read({pdfUrl}));
        reader.cancel();
        QVERIFY(!reader.busy());
        QVERIFY(completed.isEmpty());
        QVERIFY(reader.read({pdfUrl, QUrl::fromLocalFile(corrupt)}));
        QTRY_VERIFY(!reader.busy());
        QCOMPARE(completed.size(), 1);
        const auto results = completed.takeFirst().first().toList();
        QCOMPARE(results.size(), 2);
        const auto result = results[0].toMap();
        QCOMPARE(result.value("url").toUrl(), pdfUrl);
        QCOMPARE(result.value("title").toString(), QString("fixture notes.PDF"));
        QVERIFY(result.value("text").toString().contains("42 mm from the panel."));
        QVERIFY(results[1].toMap().contains("error"));
    }

    void reportsExportMarkdownAndPaginatedPdf() {
        QTemporaryDir directory;
        const auto markdown = directory.filePath("report.md");
        const auto pdf = directory.filePath("report.pdf");
        const QString title = "Cooler comparison";
        const QString body = QString("## Evidence\n\n- Alpha costs 79 EUR.\n- Beta costs 99 EUR.\n\n")
            + QString("The measured case clearance is 320 mm.\n\n").repeated(72) + "Concluding line for export.";
        QVERIFY(ReportExport::write(markdown, title, body, false));
        QFile textFile(markdown);
        QVERIFY(textFile.open(QIODevice::ReadOnly));
        QVERIFY(textFile.readAll().startsWith("# Cooler comparison\n\n## Evidence"));
        QVERIFY(ReportExport::write(pdf, title, body, true));
        QFile pdfFile(pdf);
        QVERIFY(pdfFile.open(QIODevice::ReadOnly));
        const auto bytes = pdfFile.readAll();
        QVERIFY(bytes.startsWith("%PDF-"));
        QVERIFY(bytes.endsWith("%%EOF\n"));
        QVERIFY(bytes.count("/Type /Page\n") > 1);
        QVERIFY(!ReportExport::write(directory.filePath("empty.pdf"), title, " ", true));
        QVERIFY(!QFile::exists(directory.filePath("empty.pdf")));
        QVERIFY(!ReportExport::write(directory.filePath("missing/report.pdf"), title, body, true));

        const auto extractor = QStandardPaths::findExecutable("pdftotext");
        if (!extractor.isEmpty()) {
            QProcess process;
            process.start(extractor, {pdf, "-"});
            QVERIFY(process.waitForFinished(5000));
            QCOMPARE(process.exitCode(), 0);
            const auto text = process.readAllStandardOutput();
            QVERIFY(text.contains("Cooler comparison"));
            QVERIFY(text.contains("Alpha costs 79 EUR."));
            QVERIFY(text.contains("Concluding line for export."));
        }
    }

    void scheduledResearchSavesOneReportAndRestoresState() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto script = directory.filePath("codex");
        QVERIFY(write(script,
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "from pathlib import Path\n"
            "request = json.loads(sys.stdin.read().split('\\n', 1)[1])\n"
            "assert 'PRIVATE_FIXTURE_MARKER' not in json.dumps(request)\n"
            "if request['question'].startswith('Write a concise routine report'):\n"
            "    assert len(request['sources']) == 2\n"
            "    answer = 'Scheduled result'\n"
            "else:\n"
            "    assert any(arg.startswith('web_search=') and 'live' in arg for arg in sys.argv)\n"
            "    answer = 'Evidence'\n"
            "Path(sys.argv[sys.argv.index('--output-last-message') + 1]).write_text(json.dumps(dict(answer=answer)))\n"));
        QVERIFY(QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto savedPath = qgetenv("PATH");
        const auto restorePath = qScopeGuard([&] { qputenv("PATH", savedPath); });
        qputenv("PATH", directory.path().toUtf8() + ":" + savedPath);

        Workspace workspace(directory.filePath("workspace.ini"));
        const auto schedulePath = directory.filePath("routines.ini");
        const auto claude = directory.filePath("claude");
        QVERIFY(write(claude, "#!/bin/sh\nexit 1\n"));
        QVERIFY(QFile::setPermissions(claude, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        ChatHistory chats(directory.filePath("chats.ini"), true);
        workspace.saveCompanion("Scout", "Fixture instructions");
        {
            RoutineScheduler moved(workspace, schedulePath, true);
            QVERIFY(moved.add("Move me", "Fixture", QDateTime::currentDateTime().addMSecs(300), 0));
            const auto row = moved.routines().first().toMap();
            const auto id = row.value("id").toString();
            QVERIFY(moved.edit(id, "Moved", "Fixture", row.value("next").toLongLong(),
                               QDateTime::currentMSecsSinceEpoch() + 60000, 60));
            QTest::qWait(450);
            QVERIFY(!moved.running());
            QCOMPARE(moved.routines().first().toMap().value("state").toString(), QString("ready"));
            moved.remove(id);
        }
        QString oneOff;
        {
            AgentProviderRegistry providers(directory.path(), false);
            RoutineScheduler scheduler(workspace, schedulePath, true);
            scheduler.setProviderRegistry(&providers);
            scheduler.setChatHistory(&chats);
            QVERIFY(scheduler.add("Once", "Summarize fixture sources", QDateTime::currentDateTime().addMSecs(250), 0));
            oneOff = scheduler.routines().first().toMap().value("id").toString();
            workspace.selectCompanion({});
            scheduler.toggle(oneOff);
            QTest::qWait(350);
            QCOMPARE(workspace.reports().size(), 0);
            QVERIFY(scheduler.routines().first().toMap().value("paused").toBool());
            QVERIFY(providers.deferSetup());
            scheduler.toggle(oneOff);
            scheduler.runNow(oneOff);
            QTest::qWait(100);
            QVERIFY(!scheduler.running());
            QCOMPARE(workspace.reports().size(), 0);
            QVERIFY(scheduler.routines().first().toMap().value("next").toLongLong() > 0);
            QVERIFY(providers.completeOnboarding("codex"));
            QTRY_COMPARE_WITH_TIMEOUT(workspace.reports().size(), 1, 6000);
            QCOMPARE(workspace.reports().first().toMap().value("body").toString(), QString("Scheduled result"));
            QCOMPARE(scheduler.routines().first().toMap().value("next").toLongLong(), 0);
            const auto journal = workspace.runs().first().toMap();
            QCOMPARE(journal.value("routineId").toString(), oneOff);
            QVERIFY(journal.value("scheduled").toBool());
            QVERIFY(!journal.contains("instructions"));
            QCOMPARE(journal.value("companion").toString(), QString("Scout"));
            const auto chat = chats.chat(journal.value("chatId").toString());
            QCOMPARE(chat.value("companion").toString(), QString("Scout"));
            QCOMPARE(chat.value("routineId").toString(), oneOff);
        }
        RoutineScheduler reopened(workspace, schedulePath, true);
        QCOMPARE(reopened.routines().first().toMap().value("id").toString(), oneOff);
        QCOMPARE(reopened.routines().first().toMap().value("state").toString(), QString("finished"));
        QVERIFY(reopened.add("Hourly", "Summarize fixture sources", QDateTime::currentDateTime().addSecs(3600), 60));
        const auto recurring = reopened.routines().first().toMap();
        AgentProviderRegistry registry(directory.path(), false);
        ModelPrefs prefs(directory.path(), false);
        QVERIFY(prefs.saveDefaultsForProvider("codex", {{"model", "fixture-model"}}));
        reopened.setProviderRegistry(&registry);
        reopened.setModelPrefs(&prefs);
        reopened.setChatHistory(&chats);
        const auto recurringId = recurring.value("id").toString();
        reopened.runNow(recurringId);
        QVERIFY(reopened.running());
        // Switching before either worker finishes must not redirect their sources.
        QVERIFY(registry.setActiveProvider("claude"));
        QTRY_COMPARE_WITH_TIMEOUT(workspace.reports().size(), 2, 6000);
        QCOMPARE(reopened.routines().first().toMap().value("next"), recurring.value("next"));
        const auto manual = workspace.runs().first().toMap();
        QCOMPARE(manual.value("routineId").toString(), recurringId);
        QVERIFY(!manual.value("scheduled").toBool());
        QCOMPARE(manual.value("provider").toString(), QString("codex"));
        QCOMPARE(manual.value("model").toString(), QString("fixture-model"));
        QCOMPARE(chats.chat(manual.value("chatId").toString()).value("provider").toString(), QString("codex"));

        reopened.runNow(recurringId);
        QTRY_VERIFY_WITH_TIMEOUT(!reopened.running(), 5000);
        const auto failed = workspace.runs().first().toMap();
        QCOMPARE(failed.value("state").toString(), QString("failed"));
        QCOMPARE(failed.value("provider").toString(), QString("claude"));
        QVERIFY(failed.value("runId") != manual.value("runId"));
        reopened.runNow(recurringId);
        reopened.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!reopened.running(), 5000);
        QCOMPARE(workspace.runs().size(), 4);
        QCOMPARE(workspace.runs().first().toMap().value("state").toString(), QString("stopped"));
        QCOMPARE(workspace.reports().size(), 2);

        Meetings events(workspace, directory.filePath("events"), true);
        reopened.watchMeetings(events);
        QVERIFY(registry.setActiveProvider("codex"));
        workspace.saveCompanion("Private", "PRIVATE_FIXTURE_MARKER");
        QVERIFY(reopened.saveAgent({}, "Linux", "Check public release notes", "task", "linux", true));
        const auto agentId = reopened.routines().first().toMap().value("id").toString();
        QVERIFY(events.addTask("Linux PRIVATE_FIXTURE_MARKER"));
        QVERIFY(reopened.routines().first().toMap().value("queued").toBool());
        QCOMPARE(reopened.pendingCount(), 0);
        // Changing providers before dispatch must drop automatic permission for this occurrence.
        QVERIFY(registry.setActiveProvider("claude"));
        QCOMPARE(reopened.pendingCount(), 1);
        QVERIFY(registry.setActiveProvider("codex"));
        QCoreApplication::processEvents();
        QVERIFY(!reopened.running());
        reopened.dismiss(agentId);
        QVERIFY(events.addTask("Review LINUX PRIVATE_FIXTURE_MARKER"));
        QTRY_COMPARE_WITH_TIMEOUT(workspace.reports().size(), 3, 7000);
        const auto automatic = workspace.runs().first().toMap();
        QCOMPARE(automatic.value("trigger").toString(), QString("task"));
        QCOMPARE(automatic.value("routineId").toString(), agentId);
        QVERIFY(automatic.value("scheduled").toBool());
        QVERIFY(automatic.value("matchedAt").toLongLong() > 0);
        QVERIFY(!automatic.contains("pendingId"));
        QVERIFY(!QJsonDocument::fromVariant(automatic).toJson().contains("PRIVATE_FIXTURE_MARKER"));
        QVERIFY(events.addTask("Linux PRIVATE_FIXTURE_MARKER again"));
        QCOMPARE(reopened.pendingCount(), 1);
        QCoreApplication::processEvents();
        QVERIFY(!reopened.running());
        reopened.runNow(agentId);
        QCOMPARE(reopened.pendingCount(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(workspace.reports().size(), 4, 7000);
        const auto approved = workspace.runs().first().toMap();
        QCOMPARE(approved.value("trigger").toString(), QString("task"));
        QVERIFY(!approved.value("scheduled").toBool());
    }

    void recognizesMeetingLinks() {
        QTemporaryDir directory;
        Workspace workspace(directory.filePath("workspace.ini"));
        QVERIFY(workspace.isMeetingPage(QUrl("https://meet.google.com/abc-defg-hij")));
        QVERIFY(workspace.isMeetingPage(QUrl("https://company.zoom.us/j/1234")));
        QVERIFY(workspace.isMeetingPage(QUrl("https://teams.microsoft.com/l/meetup-join/fixture")));
        QVERIFY(!workspace.isMeetingPage(QUrl("https://notzoom.us/j/1234")));
        QVERIFY(!workspace.isMeetingPage(QUrl("https://meet.google.com/landing")));
    }

#ifdef Q_OS_MACOS
    void macMeetingRecoveryChecksWaveSamplesWithoutUsingTheMicrophone() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto data = directory.filePath("meetings");
        QVERIFY(QDir().mkpath(data + "/complete"));
        QVERIFY(QDir().mkpath(data + "/empty"));
        // 16 kHz, 16-bit mono PCM. A header alone must not count as a recording.
        const QByteArray header = QByteArray::fromHex(
            "524946462401000057415645666d74201000000001000100803e0000007d0000020010006461746100010000");
        QVERIFY(write(data + "/complete/audio.wav", header + QByteArray(256, char(0))));
        QVERIFY(write(data + "/empty/audio.wav", header));
        QSettings settings(data + "/meetings.ini", QSettings::IniFormat);
        settings.setValue("records", QVariantList{
            QVariantMap{{"id", "complete"}, {"state", "capturing"}},
            QVariantMap{{"id", "empty"}, {"state", "capturing"}}
        });
        settings.sync();
        Workspace store(directory.filePath("workspace.ini"));
        Meetings recorder(store, data, true);
        QCOMPARE(recorder.entries().size(), 2);
        QCOMPARE(recorder.entries().at(0).toMap().value("state").toString(), QString("saved"));
        QCOMPARE(recorder.entries().at(1).toMap().value("state").toString(), QString("interrupted"));
        recorder.refreshDevices();
        QCOMPARE(recorder.devices().size(), 1);
        recorder.start("Unavailable input", "default", "desktop");
        QVERIFY(!recorder.captureActive());
        QVERIFY(!recorder.notice().isEmpty());
        QCOMPARE(recorder.entries().size(), 2);
    }
#else
    void meetingCapturePausesResumesAndCombinesAudio() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        QVERIFY(!ffmpeg.isEmpty());
        const auto pulse = directory.filePath("pactl");
        QVERIFY(write(pulse, "#!/bin/sh\nprintf '%s' '[{\"name\":\"fixture-mic\",\"description\":\"Test microphone\"},"
                             "{\"name\":\"fixture-output.monitor\",\"description\":\"Test output\"}]'\n"));
        QVERIFY(QFile::setPermissions(pulse, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto capture = directory.filePath("ffmpeg");
        QVERIFY(write(capture, QByteArray("#!/usr/bin/env python3\n"
            "import os, sys\n"
            "args = sys.argv[1:]\n"
            "for index in range(len(args) - 3):\n"
            "    if args[index:index+3] == ['-f', 'pulse', '-i']:\n"
            "        args[index+1] = 'lavfi'\n"
            "        args[index+3] = 'sine=frequency=600'\n"
            "if 'lavfi' in args:\n"
            "    args.insert(0, '-re')\n"
            "binary = ") + QJsonDocument(QJsonArray{ffmpeg}).toJson(QJsonDocument::Compact).mid(1).chopped(1)
            + "\nos.execv(binary, [binary] + args)\n"));
        QVERIFY(QFile::setPermissions(capture, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto savedPath = qgetenv("PATH");
        const auto restorePath = qScopeGuard([&] { qputenv("PATH", savedPath); });
        qputenv("PATH", directory.path().toUtf8() + ":" + savedPath);

        Workspace workspace(directory.filePath("workspace.ini"));
        const auto data = directory.filePath("meetings");
        Meetings meetings(workspace, data, true);
        meetings.refreshDevices();
        QTRY_COMPARE(meetings.devices().size(), 2);
        meetings.start("Synthetic capture", "fixture-mic", "fixture-output.monitor");
        QTRY_COMPARE(meetings.state(), QString("recording"));
        QTest::qWait(350);
        meetings.pause();
        QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QString("paused"), 6500);
        const auto first = QDir(data).filePath(meetings.activeId() + "/part-0000.wav");
        QVERIFY(QFileInfo(first).size() > 128);
        const auto savedSize = QFileInfo(first).size();
        QTest::qWait(150);
        QCOMPARE(QFileInfo(first).size(), savedSize);
        meetings.resume();
        QTRY_COMPARE(meetings.state(), QString("recording"));
        QTest::qWait(350);
        meetings.finishRecording();
        QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QString("idle"), 7000);
        QCOMPARE(meetings.entries().first().toMap().value("state").toString(), QString("saved"));
        const auto finalAudio = QDir(data).filePath(meetings.activeId() + "/audio.wav");
        QVERIFY(QFileInfo(finalAudio).size() > savedSize);
        QFile wave(finalAudio);
        QVERIFY(wave.open(QIODevice::ReadOnly));
        const auto header = wave.read(32);
        QCOMPARE(header.mid(0, 4), QByteArray("RIFF"));
        QCOMPARE(static_cast<unsigned char>(header.at(22)), 2);
        QVERIFY(!QFileInfo::exists(first));
        meetings.start("Discard this fixture", "fixture-mic", "");
        QTRY_COMPARE(meetings.state(), QString("recording"));
        const auto discarded = QDir(data).filePath(meetings.activeId());
        meetings.discardRecording();
        QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QString("idle"), 7000);
        QVERIFY(!QFileInfo::exists(discarded));
        QCOMPARE(meetings.entries().size(), 1);
        const auto model = directory.filePath("model.bin");
        const auto whisper = directory.filePath("whisper-cli");
        QVERIFY(write(model, "synthetic model"));
        QVERIFY(write(whisper, "#!/bin/sh\nprintf '%s' 'A dictated draft.' > draft-transcript.txt\n"));
        QVERIFY(QFile::setPermissions(whisper, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto oldEngine = qgetenv("WAYPOINT_WHISPER_CLI");
        const auto restoreEngine = qScopeGuard([&] {
            if (oldEngine.isNull())
                qunsetenv("WAYPOINT_WHISPER_CLI");
            else
                qputenv("WAYPOINT_WHISPER_CLI", oldEngine);
        });
        qputenv("WAYPOINT_WHISPER_CLI", whisper.toUtf8());
        meetings.setModelPath(model);
        QSignalSpy dictated(&meetings, &Meetings::dictated);
        meetings.startDictation("fixture-mic");
        QTRY_COMPARE(meetings.state(), QString("recording"));
        QTest::qWait(350);
        meetings.finishRecording();
        QTRY_COMPARE_WITH_TIMEOUT(dictated.size(), 1, 8500);
        QCOMPARE(dictated.first().first().toString(), QString("A dictated draft."));
        QVERIFY(meetings.tasks().isEmpty());
        QVERIFY(!meetings.entries().first().toMap().contains("keyPoints"));

        QVERIFY(write(whisper, "#!/bin/sh\nprintf '%s' 'Good morning. We approved the launch date. "
                    "Sam will send the slides by Friday. Sam will send the slides by Friday. "
                    "Do we need to order lunch? We will not book a room.' > draft-transcript.txt\n"));
        QVERIFY(QFile::setPermissions(whisper, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(meetings.autoTranscribe());
        meetings.start("Weekly review", "fixture-mic", "");
        QTRY_COMPARE(meetings.state(), QString("recording"));
        QTest::qWait(400);
        meetings.finishRecording();
        QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QString("idle"), 8500);
        const auto saved = meetings.entries().first().toMap();
        QCOMPARE(saved.value("state").toString(), QString("transcribed"));
        QCOMPARE(saved.value("keyPoints").toStringList().first(), QString("We approved the launch date."));
        QCOMPARE(meetings.tasks().size(), 1);
        QCOMPARE(meetings.tasks().first().toMap().value("text").toString(), QString("Sam will send the slides by Friday."));
        QVERIFY(workspace.reports().isEmpty());
        QCOMPARE(dictated.size(), 1);
        meetings.setAutoTranscribe(false);
        meetings.start("Manual", "fixture-mic", "");
        QTRY_COMPARE(meetings.state(), QString("recording"));
        QTest::qWait(400);
        meetings.finishRecording();
        QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QString("idle"), 8500);
        QCOMPARE(meetings.entries().first().toMap().value("state").toString(), QString("saved"));
        QVERIFY(!Meetings(workspace, data, true).autoTranscribe());

    }

#endif
    void localFollowUpsRespectDismissalAndReset() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto data = directory.filePath("meetings");
        const auto id = QString(32, 'a');
        const auto folder = data + "/" + id;
        QVERIFY(QDir().mkpath(folder));
        const auto header = QByteArray::fromHex(
            "524946462401000057415645666d74201000000001000100803e0000007d0000020010006461746100010000");
        QVERIFY(write(folder + "/audio.wav", header + QByteArray(256, char(0))));
        QSettings seed(data + "/meetings.ini", QSettings::IniFormat);
        seed.setValue("records", QVariantList{QVariantMap{{"id", id}, {"channels", 2}, {"state", "saved"}}});
        seed.sync();
        const auto engine = directory.filePath("whisper-cli");
        const auto model = directory.filePath("model.bin");
        QVERIFY(write(model, "fixture model"));
        QVERIFY(write(engine, "#!/bin/sh\nprintf '%s\\n' '(speaker 0) Päätettiin jatkaa perjantaina.' "
            "'(speaker 1) Lähetän muistiinpanot huomenna.' 'Jag ska boka lokalen.' > draft-transcript.txt\n"));
        QVERIFY(QFile::setPermissions(engine, QFile::ReadOwner | QFile::ExeOwner));
        const auto original = qgetenv("WAYPOINT_WHISPER_CLI");
        const auto restoreEngine = qScopeGuard([&] {
            if (original.isNull())
                qunsetenv("WAYPOINT_WHISPER_CLI");
            else
                qputenv("WAYPOINT_WHISPER_CLI", original);
        });
        qputenv("WAYPOINT_WHISPER_CLI", engine.toUtf8());
        Workspace store(directory.filePath("workspace.ini"));
        Meetings recorder(store, data, true);
        recorder.setModelPath(model);
        recorder.transcribe(id, "auto", "");
        QTRY_COMPARE(recorder.state(), QString("idle"));
        QCOMPARE(recorder.entries().first().toMap().value("keyPoints").toStringList(),
                 QStringList{"Päätettiin jatkaa perjantaina."});
        QCOMPARE(recorder.tasks().size(), 2);
        QCOMPARE(recorder.tasks().first().toMap().value("text").toString(), QString("Lähetän muistiinpanot huomenna."));
        recorder.removeTask(recorder.tasks().first().toMap().value("id").toString());
        recorder.transcribe(id, "auto", "");
        QTRY_COMPARE(recorder.state(), QString("idle"));
        QCOMPARE(recorder.tasks().size(), 1);
        QCOMPARE(recorder.tasks().first().toMap().value("text").toString(), QString("Jag ska boka lokalen."));
        QVERIFY(store.reports().isEmpty());
        recorder.reset();
        QVERIFY(recorder.tasks().isEmpty());
        QVERIFY(Meetings(store, data, true).tasks().isEmpty());
    }

    void meetingsImportTranscribeAndSaveNotes() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto audio = directory.filePath("fixture.wav");
        const auto realAudio = qEnvironmentVariable("WAYPOINT_SPEECH_FIXTURE");
        const bool realSpeech = !realAudio.isEmpty();
        const bool liveNotes = realSpeech && qEnvironmentVariableIsSet("WAYPOINT_LIVE_MEETING_NOTES");
        if (!realSpeech) {
            QProcess generator;
            generator.start("ffmpeg", {"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                                      "sine=frequency=600:duration=1", "-ac", "1", audio});
            QVERIFY(generator.waitForFinished(7000));
            QCOMPARE(generator.exitCode(), 0);
        }

        const auto speech = directory.filePath("whisper-cli");
        const auto model = realSpeech ? qEnvironmentVariable("WAYPOINT_SPEECH_MODEL") : directory.filePath("model.bin");
        QVERIFY(!model.isEmpty());
        if (!realSpeech) {
            QVERIFY(write(model, "fake model"));
            QVERIFY(write(speech,
                "#!/usr/bin/env python3\n"
                "import sys, wave\n"
                "from pathlib import Path\n"
                "with wave.open('audio.wav') as audio:\n"
                "    assert audio.getframerate() == 16000 and audio.getnchannels() == 1\n"
                "assert sys.argv[sys.argv.index('-l') + 1] == 'en'\n"
                "assert sys.argv[sys.argv.index('--prompt') + 1] == 'Project Juniper'\n"
                "Path('draft-transcript.txt').write_text('Project Juniper is ready. Sam owns the next review.')\n"));
            QVERIFY(QFile::setPermissions(speech, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        }

        const auto codex = directory.filePath("codex");
        QVERIFY(write(codex,
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "from pathlib import Path\n"
            "request = json.loads(sys.stdin.read().split('\\n', 1)[1])\n"
            "assert request['page_text'].strip()\n"
            "Path(sys.argv[sys.argv.index('--output-last-message') + 1]).write_text(json.dumps(dict(answer='Fixture meeting notes.')))\n"));
        QVERIFY(QFile::setPermissions(codex, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto savedPath = qgetenv("PATH");
        const bool engineWasSet = qEnvironmentVariableIsSet("WAYPOINT_WHISPER_CLI");
        const auto oldEngine = qgetenv("WAYPOINT_WHISPER_CLI");
        const auto restore = qScopeGuard([&] {
            qputenv("PATH", savedPath);
            if (engineWasSet)
                qputenv("WAYPOINT_WHISPER_CLI", oldEngine);
            else
                qunsetenv("WAYPOINT_WHISPER_CLI");
        });
        if (!liveNotes)
            qputenv("PATH", directory.path().toUtf8() + ":" + savedPath);
        if (!realSpeech)
            qputenv("WAYPOINT_WHISPER_CLI", speech.toUtf8());

        Workspace workspace(directory.filePath("workspace.ini"));
        const auto data = directory.filePath("meetings");
        QString id;
        QString verifiedNotes;
        {
            Meetings meetings(workspace, data, true);
            RoutineScheduler agents(workspace, directory.filePath("meeting-agents.ini"), true);
            agents.watchMeetings(meetings);
            QVERIFY(agents.saveAgent({}, "Check Juniper", "Look up public news", "meeting", "JUNIPER", false));
            const auto ruleId = agents.routines().first().toMap().value("id").toString();
            QVERIFY(agents.saveAgent({}, "Commitments", "Look up public news", "followUp", "review", false));
            QVERIFY(agents.saveAgent({}, "Task", "Research", "task", "", false));
            meetings.setModelPath(model);
            meetings.importAudio(QUrl::fromLocalFile(realSpeech ? realAudio : audio), "Verification meeting");
            QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QString("idle"), 7000);
            QVERIFY2(!meetings.entries().isEmpty(), qPrintable(meetings.notice()));
            id = meetings.activeId();
            QCOMPARE(meetings.entries().first().toMap().value("state").toString(), QString("saved"));
            meetings.transcribe(id, "en", realSpeech ? QString() : QString("Project Juniper"));
            QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QString("idle"), 35000);
            auto words = meetings.transcript(id);
            if (realSpeech)
                QVERIFY2(words.contains("country", Qt::CaseInsensitive), qPrintable(meetings.notice() + " " + words));
            else
                QVERIFY2(words.contains("Sam owns"), qPrintable(meetings.notice()));
            if (!realSpeech) {
                QCOMPARE(agents.pendingCount(), 2);
                QCOMPARE(agents.routines().at(1).toMap().value("pendingId"), meetings.tasks().first().toMap().value("id"));
                QCOMPARE(agents.routines().last().toMap().value("pendingId").toString(), id);
                agents.dismiss(ruleId);
                QCOMPARE(meetings.tasks().size(), 1);
                const auto task = meetings.tasks().first().toMap();
                QCOMPARE(task.value("meetingId").toString(), id);
                QCOMPARE(task.value("text").toString(), QString("Sam owns the next review."));
                meetings.setTaskDone(task.value("id").toString(), true);
                QCOMPARE(agents.pendingCount(), 0);
                meetings.transcribe(id, "en", "Project Juniper");
                QTRY_COMPARE_WITH_TIMEOUT(meetings.state(), QString("idle"), 7000);
                QCOMPARE(agents.pendingCount(), 0);
                QCOMPARE(meetings.tasks().size(), 1);
                QVERIFY(meetings.tasks().first().toMap().value("done").toBool());
                QVERIFY(!meetings.addTask("   "));
                QVERIFY(meetings.addTask("Plan next sprint"));
                QCOMPARE(agents.pendingCount(), 1);
                QCOMPARE(agents.routines().first().toMap().value("pendingId"), meetings.tasks().first().toMap().value("id"));
            }
            meetings.summarize(id);
            QTRY_COMPARE_WITH_TIMEOUT(workspace.reports().size(), 1, liveNotes ? 40000 : 7000);
            verifiedNotes = workspace.reports().first().toMap().value("body").toString();
            if (liveNotes)
                QVERIFY2(verifiedNotes.contains("country", Qt::CaseInsensitive) ||
                         verifiedNotes.contains("civic", Qt::CaseInsensitive), qPrintable(verifiedNotes));
            else
                QCOMPARE(verifiedNotes, QString("Fixture meeting notes."));
        }
        Meetings reopened(workspace, data, true);
        QVERIFY(!reopened.transcript(id).isEmpty());
        QCOMPARE(reopened.entries().first().toMap().value("summary").toString(), verifiedNotes);
        if (!realSpeech) {
            QCOMPARE(reopened.tasks().size(), 2);
            QVERIFY(reopened.tasks().last().toMap().value("done").toBool());
            Meetings guest(workspace, data, false);
            QVERIFY(guest.tasks().isEmpty());
            QVERIFY(!guest.addTask("private"));
            const auto existing = reopened.transcript(id);
            QVERIFY(write(speech, "#!/usr/bin/env python3\nimport time\ntime.sleep(10)\n"));
            QVERIFY(QFile::setPermissions(speech, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
            reopened.transcribe(id, "en", "");
            QCOMPARE(reopened.state(), QString("transcribing"));
            reopened.cancelWork();
            QTRY_COMPARE_WITH_TIMEOUT(reopened.state(), QString("idle"), 7000);
            QCOMPARE(reopened.transcript(id), existing);
        }
        workspace.saveReport("A separate report", "Keep this.");
        reopened.remove(id);
        QVERIFY(reopened.entries().isEmpty());
        if (!realSpeech) {
            QCOMPARE(reopened.tasks().size(), 1);
            QCOMPARE(reopened.tasks().first().toMap().value("text").toString(), QString("Plan next sprint"));
            reopened.removeTask(reopened.tasks().first().toMap().value("id").toString());
            QVERIFY(reopened.tasks().isEmpty());
        }
        QVERIFY(!QFileInfo::exists(QDir(data).filePath(id)));
        QCOMPARE(workspace.reports().size(), 1);
        QCOMPARE(workspace.reports().first().toMap().value("body").toString(), QString("Keep this."));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend;
        CodexCatalog codexCatalog;
        AgentProviderRegistry agentProviders(dir.path(), false);
        ModelPrefs modelPrefs(dir.path(), false);
        BrowserSettings browserSettings(dir.path(), false);
        BrowserImport browserImport;
        ContentBlocker contentBlocker(dir.path(), false);
        SiteDataManager siteDataManager(dir.path(), false);
        McpClient mcpClient(dir.path(), false);
        LibraryProjects libraryProjects(dir.path(), false);
        ExtensionRegistry extensionRegistry(dir.path(), false);
        TabLifecycle tabLifecycle;
        TaskScratchpad taskScratchpad(dir.path(), false);
        CompanionExtras companionExtras(dir.path(), false);
        ResearchGroup researchGroup;

        Workspace workspace(dir.filePath("workspace.ini"));
        workspace.setBrowserSettings(&browserSettings);
        connect(&backend, &Backend::tokenUsage, &workspace, &Workspace::recordTokenUsage);
        connect(&researchGroup, &ResearchGroup::tokenUsage, &workspace, &Workspace::recordTokenUsage);
        DocumentAttachments documentAttachments(workspace);
        TestFilePicker filePicker;
        TestFilePicker downloadPicker;
        TestFilePicker calendarPicker;
        MeetingCalendar meetingCalendar(dir.filePath("calendar.ini"), true);
        const auto chatsPath = dir.filePath("chats.ini");
        QString savedChat;
        {
            ChatHistory earlierSession(chatsPath, true);
            savedChat = earlierSession.appendExchange({}, "Compare fixture products", "Alpha is 79 EUR.");
            QVERIFY(earlierSession.select(savedChat));
            QCOMPARE(earlierSession.saveDraft(savedChat, "What did Alpha cost?"), savedChat);
        }
        ChatHistory chatHistory(chatsPath, true);
        RoutineScheduler routines(workspace, dir.filePath("routines.ini"), true);
        routines.setProviderRegistry(&agentProviders);
        {
            QSettings seed(dir.filePath("meetings/meetings.ini"), QSettings::IniFormat);
            seed.setValue("records", QVariantList{QVariantMap{
                {"id", "sample"}, {"title", "Design review"}, {"state", "transcribed"},
                {"summary", "Try the new workspace on a smaller display."},
                {"keyPoints", QStringList{"The team approved the layout."}}
            }});
            seed.setValue("tasks", QVariantList{QVariantMap{
                {"id", "task1"}, {"text", "Alex will test the workspace."}, {"meetingId", "sample"}, {"done", false}
            }});
        }
        QVERIFY(QDir().mkpath(dir.filePath("meetings/sample")));
        QVERIFY(write(dir.filePath("meetings/sample/transcript.txt"),
                      "We discussed the cobalt prototype. Alex will test the workspace."));
        Meetings meetings(workspace, dir.filePath("meetings"), true);
        routines.watchMeetings(meetings);
        routines.watchCalendar(meetingCalendar);
        meetings.setProviderRegistry(&agentProviders);
        meetings.setModelPrefs(&modelPrefs);
        WorkspaceContext workspaceContext(dir.path(), false, workspace, meetings, libraryProjects);
        siteDataManager.registerResetHandler(QStringLiteral("chats"), [&chatHistory] { chatHistory.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("chats"), [&taskScratchpad] { taskScratchpad.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("meetings"), [&meetings] { meetings.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("reports"), [&workspace] { workspace.clearReports(); });
        siteDataManager.registerResetHandler(QStringLiteral("settings"), [&browserSettings] { browserSettings.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("privacy"), [&contentBlocker] { contentBlocker.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("models"), [&modelPrefs] { modelPrefs.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("models"), [&agentProviders] { agentProviders.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("companions"), [&companionExtras] { companionExtras.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("workspace"), [&workspace] { workspace.reset(); });
        siteDataManager.registerResetHandler(QStringLiteral("workspace"), [&routines] { routines.reset(); });
        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        const auto configureWindow = [&](QQmlApplicationEngine &target, Workspace &store, ChatHistory &chats,
                                         const QString &profile) {
            store.setBrowserSettings(&browserSettings);
            auto *context = target.rootContext();
            context->setContextProperty("translator", &translator);
            context->setContextProperty("theme", &theme);
            context->setContextProperty("backend", &backend);
            context->setContextProperty("codexCatalog", &codexCatalog);
            context->setContextProperty("agentProviders", &agentProviders);
            context->setContextProperty("modelPrefs", &modelPrefs);
            context->setContextProperty("browserSettings", &browserSettings);
            context->setContextProperty("browserImport", &browserImport);
            context->setContextProperty("contentBlocker", &contentBlocker);
            context->setContextProperty("siteDataManager", &siteDataManager);
            context->setContextProperty("mcpClient", &mcpClient);
            context->setContextProperty("libraryProjects", &libraryProjects);
            context->setContextProperty("extensionRegistry", &extensionRegistry);
            context->setContextProperty("tabLifecycle", &tabLifecycle);
            context->setContextProperty("taskScratchpad", &taskScratchpad);
            context->setContextProperty("companionExtras", &companionExtras);
            context->setContextProperty("researchGroup", &researchGroup);
            context->setContextProperty("workspace", &store);
            context->setContextProperty("documentAttachments", &documentAttachments);
            context->setContextProperty("filePicker", &filePicker);
            context->setContextProperty("downloadPicker", &downloadPicker);
            context->setContextProperty("chatHistory", &chats);
            context->setContextProperty("routineScheduler", &routines);
            context->setContextProperty("meetings", &meetings);
            context->setContextProperty("meetingCalendar", &meetingCalendar);
            context->setContextProperty("calendarPicker", &calendarPicker);
            context->setContextProperty("workspaceContext", &workspaceContext);
            auto *onboarding = new ProfileOnboarding(store, &agentProviders, &modelPrefs, false, &target);
            context->setContextProperty("profileOnboarding", onboarding);
            context->setContextProperty("privateSession", false);
            context->setContextProperty("profileName", profile);
            context->setContextProperty("profileDirectory", dir.path());
            context->setContextProperty("startupPages", QStringList());
        };
        // The user can start fresh without ever loading the interrupted page.
        QVERIFY(!workspace.beginSession());
        workspace.saveSession({"http://127.0.0.1:1/interrupted"});
        configureWindow(engine, workspace, chatHistory, QDir(dir.path()).dirName());
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        {
            auto *chooser = window->findChild<QObject *>("sessionRecoveryDialog");
            QVERIFY(chooser);
            QTRY_VERIFY(chooser->property("opened").toBool());
            QCOMPARE(window->property("tabCount").toInt(), 0);
            QTest::keyClick(window, Qt::Key_Escape);
            QVERIFY(chooser->property("opened").toBool());
            auto *fresh = item(chooser->property("contentItem").value<QQuickItem *>(), "discardSession");
            QVERIFY(fresh && QMetaObject::invokeMethod(fresh, "click"));
            QTRY_VERIFY(!chooser->property("visible").toBool());
            QCOMPARE(window->property("tabCount").toInt(), 1);
            QVERIFY(workspace.sessionTabs().isEmpty());
        }
        // A clean profile can browse without an installed CLI. Setup must never
        // submit the draft that prompted it, including after a successful retry.
        {
            QTemporaryDir bin;
            QVERIFY(bin.isValid());
            const auto priorPath = qgetenv("PATH");
            const auto restorePath = qScopeGuard([&] { qputenv("PATH", priorPath); });
            qputenv("PATH", bin.path().toUtf8());
            auto *picker = window->findChild<QObject *>("providerOnboardingDialog");
            QVERIFY(picker);
            QVERIFY(QMetaObject::invokeMethod(picker, "open"));
            QTRY_VERIFY(picker->property("opened").toBool());
            auto *content = picker->property("contentItem").value<QQuickItem *>();
            QVERIFY(content);
            auto *skip = item(content, "browseWithoutAI");
            auto *confirm = item(content, "confirmProviderOnboarding");
            auto *refresh = item(content, "refreshProvidersButton");
            QVERIFY(skip && confirm && refresh);
            QVERIFY(!confirm->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(skip, "click"));
            QTRY_VERIFY(!picker->property("visible").toBool());
            QVERIFY(agentProviders.setupDeferred());
            QVERIFY(!window->property("companionVisible").toBool());
            // Browsing examples and editing a draft needs no CLI. Setup must leave it unscheduled.
            QVERIFY(QMetaObject::invokeMethod(window, "openDashboardLibrary",
                Q_ARG(QVariant, QVariant("routines")), Q_ARG(QVariant, QVariant())));
            auto *example = item(window->contentItem(), "browserUpdatesExample");
            auto *editor = window->findChild<QObject *>("routineEditor");
            QVERIFY(example && example->isVisible() && editor);
            QVERIFY(QMetaObject::invokeMethod(example, "click"));
            QTRY_VERIFY(editor->property("opened").toBool());
            QVERIFY(!picker->property("visible").toBool());
            auto *question = item(window->contentItem(), "routineQuestion");
            auto *schedule = item(window->contentItem(), "saveRoutine");
            QVERIFY(question && schedule);
            question->setProperty("text", "My unscheduled question");
            QVERIFY(QMetaObject::invokeMethod(schedule, "click"));
            QTRY_VERIFY(picker->property("opened").toBool());
            QVERIFY(QMetaObject::invokeMethod(skip, "click"));
            QTRY_VERIFY(!picker->property("visible").toBool());
            QVERIFY(editor->property("opened").toBool());
            QCOMPARE(question->property("text").toString(), QString("My unscheduled question"));
            QVERIFY(QMetaObject::invokeMethod(editor, "reject"));
            QTRY_VERIFY(!editor->property("visible").toBool());
            QVERIFY(routines.routines().isEmpty());
            window->setProperty("libraryVisible", false);
            QVERIFY(QMetaObject::invokeMethod(window, "toggleCompanion"));
            auto *draft = item(window->contentItem(), "prompt");
            auto *send = item(window->contentItem(), "sendCompanionMessage");
            QVERIFY(draft && send);
            QTRY_COMPARE(draft->property("text").toString(), QString("What did Alpha cost?"));
            QVERIFY(QMetaObject::invokeMethod(send, "click"));
            QTRY_VERIFY(picker->property("opened").toBool());
            const auto fakeTool = bin.filePath("codex");
            QVERIFY(write(fakeTool, "#!/bin/sh\nexit 1\n"));
            QVERIFY(QFile::setPermissions(fakeTool, QFile::ReadOwner | QFile::ExeOwner));
            QVERIFY(QMetaObject::invokeMethod(refresh, "click"));
            QTRY_VERIFY(confirm->isEnabled());
            QCOMPARE(picker->property("selectedProvider").toString(), QString("codex"));
            QVERIFY(QMetaObject::invokeMethod(confirm, "click"));
            QTRY_VERIFY(!picker->property("visible").toBool());
            QVERIFY(!agentProviders.setupDeferred());
            QVERIFY(!window->property("companionRunning").toBool());
            QCOMPARE(draft->property("text").toString(), QString("What did Alpha cost?"));
            // Switch an already configured profile through the visible companion control.
            const auto otherTool = bin.filePath("claude");
            QVERIFY(QFile::copy(fakeTool, otherTool));
            auto *toggle = item(window->contentItem(), "switchProviderButton");
            QVERIFY(toggle && toggle->isVisible());
            QVERIFY(toggle->property("text").toString().contains("Codex"));
            QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
            QTRY_VERIFY(picker->property("opened").toBool());
            auto *claude = item(content, "selectProvider-claude");
            QVERIFY(claude && claude->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(claude, "click"));
            QVERIFY(QMetaObject::invokeMethod(confirm, "click"));
            QTRY_VERIFY(!picker->property("visible").toBool());
            QCOMPARE(agentProviders.activeProvider(), QString("claude"));
            QCOMPARE(AgentProviderRegistry(dir.path(), false).activeProvider(), QString("claude"));
            QVERIFY(toggle->property("text").toString().contains("Claude"));
            QCOMPARE(draft->property("text").toString(), QString("What did Alpha cost?"));
            QVERIFY(!window->property("companionRunning").toBool());
        }
        agentProviders.reset();
        window->setProperty("browserStatus", QString());

        auto *dashboard = item(window->contentItem(), "workspaceDashboard");
        QVERIFY(dashboard && dashboard->isVisible());
        auto *point = item(dashboard, "meetingPoint-0");
        QVERIFY(point && point->property("text").toString() == "The team approved the layout.");
        auto *suggestion = item(dashboard, "dashboardTask-0");
        QVERIFY(suggestion && QMetaObject::invokeMethod(suggestion, "click"));
        QTRY_VERIFY(meetings.tasks().first().toMap().value("done").toBool());
        auto *done = item(dashboard, "showCompletedTasks");
        QVERIFY(done && QMetaObject::invokeMethod(done, "click"));
        suggestion = item(dashboard, "dashboardTask-0");
        QVERIFY(suggestion && suggestion->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(suggestion, "click"));
        QTRY_VERIFY(!meetings.tasks().first().toMap().value("done").toBool());
        auto *draftTask = item(dashboard, "newDashboardTask");
        QVERIFY(draftTask);
        draftTask->setProperty("text", "Send the notes");
        QVERIFY(QMetaObject::invokeMethod(draftTask, "accepted"));
        QCOMPARE(meetings.tasks().size(), 2);
        {
            auto *review = item(dashboard, "reviewWorkspaceContext");
            auto *agent = item(window->contentItem(), "companion");
            QVERIFY(review && agent);
            QVERIFY(workspace.saveMemory({}, "Omit my profile note"));
            QVERIFY(QMetaObject::invokeMethod(review, "click"));
            QTRY_VERIFY(item(window->contentItem(), "attachWorkspaceContext"));
            auto *preview = item(window->contentItem(), "contextPreview");
            QVERIFY(preview && preview->property("text").toString().contains("Send the notes"));
            QVERIFY(preview->property("text").toString().contains("Omit my profile note"));
            for (const auto &key : {"notes", "meetings", "projects", "tasks"}) {
                auto *box = item(window->contentItem(), QString("contextInclude-") + key);
                QVERIFY(box && QMetaObject::invokeMethod(box, "click"));
            }
            auto *attach = item(window->contentItem(), "attachWorkspaceContext");
            QVERIFY(!attach->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(item(window->contentItem(), "contextInclude-tasks"), "click"));
            QVERIFY(attach->isEnabled());
            QVERIFY(agent->property("attachedPages").value<QJSValue>().toVariant().toList().isEmpty());
            QVERIFY(QMetaObject::invokeMethod(item(window->contentItem(), "attachWorkspaceContext"), "click"));
            QTRY_VERIFY(!item(window->contentItem(), "attachWorkspaceContext"));
            const auto sources = agent->property("attachedPages").value<QJSValue>().toVariant().toList();
            QCOMPARE(sources.size(), 1);
            QCOMPARE(sources.first().toMap().value("text").toString(), workspaceContext.preview());
            QVariant draft;
            QVERIFY(QMetaObject::invokeMethod(agent, "draftRequest", Q_RETURN_ARG(QVariant, draft),
                                              Q_ARG(QVariant, QVariant("ask"))));
            const auto request = draft.canConvert<QJSValue>() ? draft.value<QJSValue>().toVariant().toMap() : draft.toMap();
            QVERIFY(!request.value("useMemory").toBool());
            const auto attached = request.value("sources").toList();
            QCOMPARE(attached.size(), 1);
            const auto content = attached.first().toMap().value("text").toString();
            QVERIFY(content.contains("Send the notes"));
            QVERIFY(!content.contains("Omit my profile note"));
            QVERIFY(!content.contains("Design review"));
            QVERIFY(!content.contains("The team approved the layout."));
            QVERIFY(!window->property("companionRunning").toBool());
            meetings.setTaskDone("task1", true);
            QVERIFY(agent->property("attachedPages").value<QJSValue>().toVariant().toList().isEmpty());
            meetings.setTaskDone("task1", false);
            QVERIFY(workspace.saveMemory({}, {}));
        }
        {
            const auto pinned = chatHistory.appendExchange({}, "Pinned conversation", "Answer");
            const auto recent = chatHistory.appendExchange({}, "Another conversation", "Answer");
            QVERIFY(chatHistory.setPinned(pinned, true));
            QTRY_VERIFY(item(dashboard, "dashboard-chats-0"));
            const auto firstChat = [&]() {
                const auto *row = item(dashboard, "dashboard-chats-0");
                const auto data = row ? row->property("modelData") : QVariant();
                const auto entry = data.canConvert<QJSValue>() ? data.value<QJSValue>().toVariant() : data;
                return entry.toMap().value("id").toString();
            };
            QTRY_COMPARE(firstChat(), pinned);
            QVERIFY(chatHistory.setArchived(pinned, true));
            QTRY_COMPARE(firstChat(), recent);
            QVERIFY(chatHistory.remove(pinned));
            QVERIFY(chatHistory.remove(recent));
        }
        auto *taskOptions = item(dashboard, "taskOptions-1");
        QVERIFY(taskOptions && QMetaObject::invokeMethod(taskOptions, "click"));
        QTRY_VERIFY(item(window->contentItem(), "skillFromTask-1"));
        QVERIFY(QMetaObject::invokeMethod(item(window->contentItem(), "skillFromTask-1"), "click"));
        auto *skillDraft = window->findChild<QObject *>("skillEditor");
        QTRY_VERIFY(skillDraft && skillDraft->property("opened").toBool());
        auto *skillSteps = item(window->contentItem(), "skillInstructions");
        QVERIFY(skillSteps && skillSteps->property("text").toString() == "Alex will test the workspace.");
        QVERIFY(workspace.workflows().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(skillDraft, "reject"));
        QTRY_VERIFY(!skillDraft->property("visible").toBool());
        window->setProperty("libraryVisible", false);
        dashboard = item(window->contentItem(), "workspaceDashboard");
        auto *source = item(dashboard, "taskSource-1");
        QVERIFY(source && QMetaObject::invokeMethod(source, "click"));
        QCOMPARE(window->property("libraryMode").toString(), QString("meetings"));
        window->setProperty("libraryVisible", false);
        dashboard = item(window->contentItem(), "workspaceDashboard");
        QVERIFY(dashboard);
        auto *toggle = item(window->contentItem(), "toggleDashboard");
        auto *compact = item(window->contentItem(), "compactDashboard");
        QVERIFY(toggle && compact && !compact->isVisible());
        QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
        QTRY_VERIFY(compact->isVisible());
        auto *floatButton = item(window->contentItem(), "compactFloatDashboard");
        QVERIFY(floatButton && floatButton->isVisible());
        QVERIFY(QMetaObject::invokeMethod(floatButton, "click"));
        const auto floating = [&]() {
            return qobject_cast<QQuickWindow *>(engine.newQObject(window).property("floatingDashboard").toQObject());
        };
        QTRY_VERIFY(floating() && floating()->isVisible());
        {
            auto *draft = item(floating()->contentItem(), "floatingTaskDraft");
            QVERIFY(draft);
            draft->setProperty("text", "Check the popout");
            QVERIFY(QMetaObject::invokeMethod(draft, "accepted"));
            QTRY_COMPARE(meetings.tasks().first().toMap().value("text").toString(), QString("Check the popout"));
            auto *task = item(floating()->contentItem(), "floatingTask-0");
            QVERIFY(task && QMetaObject::invokeMethod(task, "click"));
            QTRY_VERIFY(meetings.tasks().first().toMap().value("done").toBool());
            meetings.removeTask(meetings.tasks().first().toMap().value("id").toString());
            QVERIFY(floating()->close());
            QTRY_VERIFY(!floating());
            QVERIFY(window->isVisible() && compact->isVisible());
            QCOMPARE(meetings.state(), QString("idle"));
        }
        workspace.saveReport("Laptop comparison", "Compare battery life and weight.");
        QTRY_VERIFY(item(dashboard, "dashboard-meetings-0"));
        if (const auto path = qEnvironmentVariable("WAYPOINT_DASHBOARD_SCREENSHOT"); !path.isEmpty()) {
            QTest::qWait(300);
            QVERIFY(window->grabWindow().save(path));
        }
        QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
        QTRY_VERIFY(!compact->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item(dashboard, "dashboard-meetings-0"), "click"));
        QCOMPARE(window->property("libraryMode").toString(), QString("meetings"));
        auto *detailText = item(window->contentItem(), "meetingDetailText");
        QVERIFY(detailText);
        QTRY_COMPARE(detailText->property("text").toString(), QString("Try the new workspace on a smaller display."));
        auto *meetingSearch = item(window->contentItem(), "meetingSearch");
        auto *meetingList = item(window->contentItem(), "meetingList");
        QVERIFY(meetingSearch && meetingList);
        for (const auto &query : {"DESIGN", "smaller", "approved"}) {
            meetingSearch->setProperty("text", QString::fromLatin1(query));
            QTRY_COMPARE(meetingList->property("count").toInt(), 1);
        }
        meetingSearch->setProperty("text", "COBALT");
        QTRY_COMPARE(meetingList->property("count").toInt(), 1);
        QTRY_VERIFY(item(window->contentItem(), "meetingResult-sample"));
        QVERIFY(QMetaObject::invokeMethod(item(window->contentItem(), "meetingResult-sample"), "click"));
        QTRY_COMPARE(detailText->property("selectedText").toString(), QString("cobalt"));
        QVERIFY(QMetaObject::invokeMethod(window, "openAgentSource", Q_ARG(QVariant, QVariant("sample")),
                                          Q_ARG(QVariant, QVariant("Alex will test the workspace."))));
        QTRY_COMPARE(detailText->property("selectedText").toString(), QString("Alex will test the workspace."));
        meetingSearch->setProperty("text", "unmatched term");
        QTRY_COMPARE(meetingList->property("count").toInt(), 0);
        QVERIFY(!detailText->isVisible());
        QVERIFY(QMetaObject::invokeMethod(window, "openDashboardMeeting", Q_ARG(QVariant, QVariant("sample"))));
        QTRY_VERIFY(detailText->isVisible() && meetingSearch->property("text").toString().isEmpty());
        window->setProperty("libraryVisible", false);
        dashboard = item(window->contentItem(), "workspaceDashboard");
        QVERIFY(dashboard);
        QTRY_VERIFY(item(dashboard, "dashboard-reports-0"));
        QVERIFY(QMetaObject::invokeMethod(item(dashboard, "dashboard-reports-0"), "click"));
        QCOMPARE(window->property("libraryMode").toString(), QString("reports"));
        QCOMPARE(engine.newQObject(window).property("selectedReport").property("title").toString(), QString("Laptop comparison"));
        window->setProperty("libraryVisible", false);
        window->setProperty("selectedReport", QVariant::fromValue(nullptr));
        workspace.clearReports();
        QTRY_VERIFY(item(window->contentItem(), "workspaceDashboard"));

        auto *address = item(window->contentItem(), "addressField");
        QVERIFY(address);
        {
            const QSize originalSize = window->size();
            const auto capture = [&](const QString &name, QQuickItem *accentButton = nullptr) {
                const auto folder = qEnvironmentVariable("WAYPOINT_TEST_UI_DIR");
                if (folder.isEmpty())
                    return;
                const auto shot = window->grabWindow();
                QVERIFY(shot.save(QDir(folder).filePath(name + ".png")));
                if (accentButton) {
                    // Sample the rendered fill inside the left padding, clear of text and corners.
                    const auto point = accentButton->mapToScene(QPointF(8, accentButton->height() / 2));
                    const auto pixel = (point * shot.devicePixelRatio()).toPoint();
                    QVERIFY(shot.valid(pixel));
                    QCOMPARE(shot.pixelColor(pixel).rgb(), theme.accent().rgb());
                }
            };
            auto *toggle = item(window->contentItem(), "toggleActivitySidebar");
            auto *send = item(window->contentItem(), "sendCompanionMessage");
            auto *providerSwitch = item(window->contentItem(), "switchProviderButton");
            QVERIFY(toggle && send && providerSwitch);
            window->resize(720, 780);
            QTRY_VERIFY(!window->property("sidebarDocked").toBool());
            QTRY_VERIFY(address->width() >= 94 && send->isVisible()
                        && send->mapToScene(QPointF(send->width(), 0)).x() <= window->width());
            QTRY_VERIFY(providerSwitch->isVisible() && providerSwitch->width() > 0
                        && providerSwitch->mapToScene(QPointF(providerSwitch->width(), 0)).x() <= window->width());
            QTest::qWait(150);
            capture("compact");
            QVERIFY(QMetaObject::invokeMethod(toggle, "click"));
            auto *drawer = window->findChild<QObject *>("activityDrawer");
            QVERIFY(drawer);
            QTRY_VERIFY(drawer->property("opened").toBool());
            auto *side = drawer->property("contentItem").value<QQuickItem *>();
            QVERIFY(side);
            auto *routinesButton = item(side, "sideRoutines");
            QVERIFY(routinesButton && routinesButton->isVisible());
            QVERIFY(QMetaObject::invokeMethod(routinesButton, "click"));
            QTRY_VERIFY(!drawer->property("visible").toBool());
            QCOMPARE(window->property("libraryMode").toString(), QString("routines"));
            capture("routines");
            auto *preset = item(window->contentItem(), "meetingAgentExample");
            QVERIFY(preset && QMetaObject::invokeMethod(preset, "click"));
            auto *agentEditor = window->findChild<QObject *>("routineEditor");
            QTRY_VERIFY(agentEditor && agentEditor->property("opened").toBool());
            auto *trigger = item(window->contentItem(), "agentTrigger");
            auto *keyword = item(window->contentItem(), "agentKeyword");
            auto *automatic = item(window->contentItem(), "agentAutomatic");
            auto *saveAgent = item(window->contentItem(), "saveRoutine");
            QVERIFY(trigger && keyword && automatic && saveAgent);
            QCOMPARE(trigger->property("currentIndex").toInt(), 0);
            QCOMPARE(keyword->property("text").toString(), QString("Linux"));
            QVERIFY(!automatic->property("checked").toBool());
            QVERIFY(routines.routines().isEmpty());
            QVERIFY(agentProviders.setActiveProvider("codex"));
            QVERIFY(automatic->isEnabled());
            QTest::qWait(150);
            capture("agents-editor");
            QVERIFY(QMetaObject::invokeMethod(automatic, "click"));
            QVERIFY(automatic->property("checked").toBool());
            QVERIFY(agentProviders.setActiveProvider("claude"));
            QVERIFY(!automatic->property("checked").toBool());
            agentProviders.reset();
            trigger->setProperty("currentIndex", 1);
            item(window->contentItem(), "routineName")->setProperty("text", "Linux release check");
            QVERIFY(QMetaObject::invokeMethod(saveAgent, "click"));
            QTRY_VERIFY(!agentEditor->property("visible").toBool());
            QCOMPARE(routines.routines().size(), 1);
            const auto rule = routines.routines().first().toMap();
            const auto ruleId = rule.value("id").toString();
            QCOMPARE(rule.value("trigger").toString(), QString("task"));
            QVERIFY(rule.value("autoProvider").toString().isEmpty());
            window->setProperty("libraryVisible", false);
            QVERIFY(meetings.addTask("Check Linux support before the next release"));
            QCOMPARE(routines.pendingCount(), 1);
            auto *reviewAgent = item(window->contentItem(), "reviewAgentMatches");
            QTRY_VERIFY(reviewAgent && reviewAgent->isVisible());
            QVERIFY(QMetaObject::invokeMethod(reviewAgent, "click"));
            QTRY_COMPARE(window->property("libraryMode").toString(), QString("routines"));
            QTRY_VERIFY(item(window->contentItem(), "dismissMatch-" + ruleId));
            auto *match = item(window->contentItem(), "agentMatch-" + ruleId);
            QTRY_VERIFY(match && match->property("text").toString().contains("Check Linux support"));
            QTest::qWait(150);
            capture("agents");
            QVERIFY(QMetaObject::invokeMethod(item(window->contentItem(), "dismissMatch-" + ruleId), "click"));
            QCOMPARE(routines.pendingCount(), 0);
            QVERIFY(!routines.running());
            routines.remove(ruleId);
            meetings.removeTask(meetings.tasks().first().toMap().value("id").toString());
            const auto calendarFile = dir.filePath("planning.ics");
            const auto starts = QDateTime::currentDateTimeUtc().addSecs(600).toString("yyyyMMdd'T'hhmmss'Z'");
            QVERIFY(write(calendarFile, "BEGIN:VCALENDAR\nBEGIN:VEVENT\nUID:sync\nSUMMARY:Weekly design review\n"
                "DTSTART:" + starts.toUtf8() + "\nRRULE:FREQ=DAILY;COUNT=3\nEND:VEVENT\nEND:VCALENDAR\n"));
            calendarPicker.urls = {QUrl::fromLocalFile(calendarFile).toString()};
            QVERIFY(QMetaObject::invokeMethod(window, "showCalendar"));
            auto *chooseCalendar = item(window->contentItem(), "chooseCalendar");
            QVERIFY(chooseCalendar && QMetaObject::invokeMethod(chooseCalendar, "click"));
            QTRY_COMPARE(meetingCalendar.events().size(), 3);
            QVERIFY(!meetingCalendar.connected() && meetingCalendar.reminder().isEmpty());
            auto *linkCalendar = item(window->contentItem(), "linkCalendar");
            QVERIFY(linkCalendar && QMetaObject::invokeMethod(linkCalendar, "click"));
            QTRY_VERIFY(meetingCalendar.connected() && !meetingCalendar.busy());
            QTest::qWait(150);
            capture("upcoming");
            window->setProperty("libraryVisible", false);
            auto *alert = item(window->contentItem(), "workspaceDashboard");
            QVERIFY(alert);
            auto *showReminder = item(alert, "openCalendarReminder");
            QTRY_VERIFY(showReminder && showReminder->isVisible());
            QVERIFY(QMetaObject::invokeMethod(showReminder, "click"));
            QTRY_COMPARE(window->property("libraryMode").toString(), QString("meetings"));
            auto *disconnect = item(window->contentItem(), "disconnectCalendar");
            QVERIFY(disconnect && QMetaObject::invokeMethod(disconnect, "click"));
            QVERIFY(meetingCalendar.events().isEmpty() && !meetingCalendar.connected());
            QCOMPARE(meetings.state(), QString("idle"));
            QVERIFY(QMetaObject::invokeMethod(window, "navigate", Q_ARG(QVariant, QVariant("waypoint://agents"))));
            QTRY_COMPARE(window->property("libraryMode").toString(), QString("routines"));
            QVERIFY(routines.saveAgent({}, "Briefing watch", "News", "task", "Juniper watch", false));
            const auto quickSearch = [&](const QString &text) {
                QTest::keyClick(window, Qt::Key_K, Qt::ControlModifier);
                QTRY_VERIFY(item(window->contentItem(), "universalSearchInput"));
                auto *input = item(window->contentItem(), "universalSearchInput");
                QTRY_VERIFY(input->hasActiveFocus());
                input->setProperty("text", text);
                QTest::keyClick(window, Qt::Key_Return);
                QTRY_VERIFY(!item(window->contentItem(), "universalSearchInput"));
            };
            quickSearch("juniper watch");
            auto *routineSearch = item(window->contentItem(), "routineSearch");
            QTRY_VERIFY(routineSearch && routineSearch->property("text").toString() == "Briefing watch");
            routines.remove(routines.routines().first().toMap().value("id").toString());
            quickSearch("Send the notes");
            auto *taskDetails = window->findChild<QObject *>("taskDetails");
            QTRY_VERIFY(taskDetails && taskDetails->property("opened").toBool());
            auto *taskDetailText = item(window->contentItem(), "taskDetailText");
            QVERIFY(taskDetailText && taskDetailText->property("text").toString() == "Send the notes");
            auto *toggleDone = item(window->contentItem(), "toggleTaskDone");
            QVERIFY(toggleDone && QMetaObject::invokeMethod(toggleDone, "click"));
            QTRY_VERIFY(!taskDetails->property("visible").toBool());
            QVERIFY(meetings.tasks().first().toMap().value("done").toBool());
            meetings.setTaskDone(meetings.tasks().first().toMap().value("id").toString(), false);
            quickSearch("design review");
            QTRY_COMPARE(window->property("libraryMode").toString(), QString("meetings"));
            QVERIFY(QMetaObject::invokeMethod(window, "openSkills", Q_ARG(QVariant, QVariant())));
            auto *skills = item(window->contentItem(), "skillList");
            QTRY_VERIFY(skills && skills->isVisible() && skills->property("count").toInt() > 0);
            QVERIFY(workspace.workflows().isEmpty());
            window->setProperty("libraryVisible", false);
            window->resize(1280, 800);
            QTRY_VERIFY(window->property("sidebarDocked").toBool());
            QVERIFY(QMetaObject::invokeMethod(window, "toggleCompanion"));
            QTRY_VERIFY(item(window->contentItem(), "dashboardDraft"));
            auto *draft = item(window->contentItem(), "dashboardDraft");
            auto *edit = item(window->contentItem(), "reviewDashboardDraft");
            QVERIFY(edit);
            QTRY_VERIFY(draft->isVisible());
            QCOMPARE(draft->property("text").toString(), QString("What did Alpha cost?"));
            QTest::qWait(180);
            capture("workspace", edit);
            workspace.recordRun("Review product brief", "ask", "finished", "Fixture highlights");
            QTRY_VERIFY(item(window->contentItem(), "dashboard-activity-0"));
            auto *workspaceFloat = item(window->contentItem(), "workspaceFloatDashboard");
            QVERIFY(workspaceFloat && workspaceFloat->isVisible());
            QVERIFY(QMetaObject::invokeMethod(workspaceFloat, "click"));
            QTRY_VERIFY(floating() && item(floating()->contentItem(), "dashboard-activity-0"));
            if (const auto folder = qEnvironmentVariable("WAYPOINT_TEST_UI_DIR"); !folder.isEmpty()) {
                QTest::qWait(200);
                QVERIFY(floating()->grabWindow().save(QDir(folder).filePath("floating.png")));
            }
            QVERIFY(QMetaObject::invokeMethod(workspaceFloat, "click"));
            QTRY_VERIFY(!floating());
            window->requestActivate();
            auto *historySwitch = item(window->contentItem(), "toggleRecentActivity");
            QVERIFY(historySwitch && QMetaObject::invokeMethod(historySwitch, "click"));
            QTRY_VERIFY(!item(window->contentItem(), "dashboard-activity-0"));
            QVERIFY(QMetaObject::invokeMethod(historySwitch, "click"));
            QTRY_VERIFY(item(window->contentItem(), "dashboard-activity-0"));
            draft->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_End);
            QTest::keyClick(window, Qt::Key_X);
            QTRY_COMPARE(draft->property("text").toString(), QString("What did Alpha cost?x"));
            auto *webMode = item(window->contentItem(), "dashboardWebMode");
            auto *chatMode = item(window->contentItem(), "dashboardChatMode");
            QVERIFY(webMode && chatMode);
            QVERIFY(QMetaObject::invokeMethod(webMode, "click"));
            QTRY_VERIFY(!draft->isVisible());
            QVERIFY(!edit->isEnabled());
            auto *search = item(window->contentItem(), "dashboardSearch");
            QVERIFY(search && search->hasActiveFocus());
            search->setProperty("text", "sample search");
            QTRY_VERIFY(edit->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(chatMode, "click"));
            QTRY_VERIFY(draft->hasActiveFocus());
            QCOMPARE(draft->property("text").toString(), QString("What did Alpha cost?x"));
            QTest::keyClick(window, Qt::Key_End);
            QTest::keyClick(window, Qt::Key_Backspace);
            QVERIFY(QMetaObject::invokeMethod(edit, "click"));
            auto *prompt = item(window->contentItem(), "prompt");
            QVERIFY(prompt);
            QTRY_VERIFY(prompt->hasActiveFocus());
            QCOMPARE(prompt->property("text").toString(), QString("What did Alpha cost?"));
            QVERIFY(!window->property("companionRunning").toBool());
            const auto answer = QString("Opening paragraph.\n\n") + QString("More detail about design. ").repeated(75)
                + "\nPrivate middle marker\nhttps://example.org/evidence\n"
                + QString("Other evidence. ").repeated(120) + "\n\nClosing recommendation.";
            const auto longChat = chatHistory.appendExchange({}, "Review the design", answer);
            QVERIFY(!longChat.isEmpty());
            QVERIFY(QMetaObject::invokeMethod(window, "resumeChat", Q_ARG(QVariant, QVariant(longChat))));
            auto *expand = item(window->contentItem(), "expandChatReplies");
            auto *transcript = item(window->contentItem(), "chatTranscript");
            auto *copy = item(window->contentItem(), "copyChatResult");
            auto *scroll = item(window->contentItem(), "companionBodyScroll");
            QVERIFY(expand && transcript && copy && scroll);
            QTRY_VERIFY(expand->isVisible());
            const auto compactText = transcript->property("text").toString();
            QVERIFY(compactText.contains("Opening paragraph.") && compactText.contains("Closing recommendation."));
            QVERIFY(compactText.contains("https://example.org/evidence"));
            QVERIFY(!compactText.contains("Private middle marker"));
            QVERIFY(QMetaObject::invokeMethod(copy, "click"));
            QCOMPARE(QGuiApplication::clipboard()->text(), answer);
            expand->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Space);
            QTRY_VERIFY(transcript->property("text").toString().contains(answer));
            auto *flick = scroll->property("contentItem").value<QQuickItem *>();
            QVERIFY(flick);
            QTRY_VERIFY(scroll->property("pendingFraction").toReal() < 0);
            QTRY_VERIFY(flick->property("contentHeight").toReal() - flick->height() > 350);
            flick->setProperty("contentY", 310);
            QVERIFY(QMetaObject::invokeMethod(window, "resumeChat", Q_ARG(QVariant, QVariant(savedChat))));
            QVERIFY(chatHistory.chat(longChat).value("expandedReplies").toBool());
            QVERIFY(QMetaObject::invokeMethod(window, "resumeChat", Q_ARG(QVariant, QVariant(longChat))));
            QTRY_VERIFY(scroll->property("pendingFraction").toReal() < 0);
            QTRY_VERIFY(qAbs(flick->property("contentY").toReal() - 310) < 10);
            QVERIFY(transcript->property("text").toString().contains(answer));
            QVERIFY(QMetaObject::invokeMethod(expand, "click"));
            QCOMPARE(transcript->property("text").toString(), compactText);
            QVERIFY(QMetaObject::invokeMethod(window, "resumeChat", Q_ARG(QVariant, QVariant(savedChat))));
            QVERIFY(chatHistory.remove(longChat));
            QVERIFY(QMetaObject::invokeMethod(window, "toggleFloatingDashboard"));
            QTRY_VERIFY(floating() && item(floating()->contentItem(), "dashboard-activity-0"));
            QVERIFY(QMetaObject::invokeMethod(item(floating()->contentItem(), "dashboard-activity-0"), "click"));
            QTRY_VERIFY(window->property("libraryVisible").toBool());
            QCOMPARE(window->property("libraryMode").toString(), QString("runs"));
            QCOMPARE(engine.newQObject(window).property("selectedReport").property("goal").toString(),
                     QString("Review product brief"));
            QVERIFY(floating()->isVisible());
            QVERIFY(floating()->close());
            QTRY_VERIFY(!floating());
            window->setProperty("libraryVisible", false);
            window->requestActivate();
            window->resize(originalSize);
        }
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
        QTRY_VERIFY(address->hasActiveFocus());

        QTest::keyClick(window, Qt::Key_J, Qt::ControlModifier);
        QTRY_VERIFY(!window->property("companionVisible").toBool());
        QTest::keyClick(window, Qt::Key_J, Qt::ControlModifier);
        QTRY_VERIFY(window->property("companionVisible").toBool());

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            while (auto *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [socket] {
                    const QByteArray request = socket->peek(8192);
                    if (!request.contains("\r\n\r\n"))
                        return;
                    socket->readAll();
                    const bool signedIn = request.toLower().contains("\r\ncookie: waypoint_fixture=active");
                    QByteArray body = request.startsWith("GET /form ")
                        ? QByteArray("<title>Form</title><form method='post' onsubmit='return false'>"
                                     "<label>Item <input type='text' id='item'></label>"
                                     "<label>Color <select id='color'><option value=''>Choose</option><option value='yellow'>Yellow</option></select></label>"
                                     "<button onclick=\"document.getElementById('result').textContent = "
                                     "'Saved: ' + document.getElementById('item').value + ' / ' + "
                                     "document.getElementById('color').value\">Save item</button>"
                                     "<p id='result'>Nothing saved</p></form>")
                        : QByteArray("<title>Start</title><p>Workflow start</p>");
                    if (request.startsWith("GET /catalog "))
                        body = QByteArray("<title>Catalog</title><main><a href='https://'>Broken listing</a>"
                               "<a href='/alpha'>Alpha item</a>"
                               "<a href='/beta'>Beta item</a><a href='/logout'>Log out</a>"
                               "<a href='https://invalid.example/'>Outside</a>")
                            + (signedIn ? "Account session</main>" : "Guest session</main>");
                    else if (request.startsWith("GET /member-")) {
                        if (!signedIn)
                            body = "<title>Sign in</title><main>Sign in required</main>";
                        else if (request.startsWith("GET /member-catalog "))
                            body = "<title>Member catalog</title><main>Account session"
                                   "<a href='/member-alpha'>Alpha</a><a href='/member-beta'>Beta</a>"
                                   "<a href='/logout'>Log out</a></main>";
                        else if (request.startsWith("GET /member-alpha "))
                            body = "<title>Member Alpha</title><main>Member Alpha: 73 EUR</main>";
                        else
                            body = "<title>Member Beta</title><main>Member Beta: 91 EUR</main>";
                    }
                    else if (request.startsWith("GET /alpha "))
                        body = "<title>Alpha</title><main>Alpha: 79 EUR, 240 mm</main>";
                    else if (request.startsWith("GET /beta ") || request.startsWith("GET /beta?"))
                        body = "<title>Beta</title><main>Beta: 99 EUR, 360 mm</main>";
                    else if (request.startsWith("GET /worker-filter ") || request.startsWith("GET /worker-filter?"))
                        body = "<title>Filter catalog</title><main>"
                               "<label>Catalog query <input type='search' id='query' oninput=\"preview.textContent=this.value\"></label>"
                               "<label>Radiator size <select id='size' aria-label='Radiator size'><option value=''>Any size</option>"
                               "<option value='240'>240 mm</option></select></label>"
                               "<button onclick=\"result.textContent=query.value === 'arctic' &amp;&amp; size.value === '240' "
                               "? 'Matching cooler: 119 EUR' : 'Missing filters'\">Show matching coolers</button>"
                               "<p id='preview'></p><p id='result'>Waiting for filters</p></main>";
                    else if (request.startsWith("GET /worker-extras "))
                        body = "<title>Extras</title><main><p id='extra'>Alternate cooler: 129 EUR</p>"
                               "<button onclick=\"extra.hidden=true\">Hide the price</button></main>";
                    else if (request.startsWith("GET /selection "))
                        body = "<title>Selected product note</title><p id='sample'>Twenty-five millimeters.</p>"
                               "<aside>Unselected material must stay out of the attachment.</aside>"
                               "<script>const range = document.createRange();"
                               "range.selectNodeContents(document.getElementById('sample'));"
                               "window.getSelection().addRange(range);</script>";
                    const QByteArray cookie = request.startsWith("GET /start ")
                        ? "Set-Cookie: waypoint_fixture=active; HttpOnly; Path=/\r\n" : "";
                    const bool download = request.startsWith("GET /download?");
                    const QByteArray content = download
                        ? "Content-Type: application/octet-stream\r\nContent-Disposition: attachment; filename=fixture.txt\r\n"
                        : "Content-Type: text/html; charset=utf-8\r\n";
                    const bool slowDownload = request.startsWith("GET /download?fixture=slow ");
                    if (download)
                        body = "Fixture download content";
                    socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\n" + content + cookie + "Content-Length: "
                                  + QByteArray::number(slowDownload ? 10000000 : body.size()) + "\r\n\r\n" + body);
                    if (!slowDownload)
                        socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });

        const auto script = dir.filePath("codex");
        QVERIFY(write(script,
            "#!/usr/bin/env python3\n"
            "import json, sys\n"
            "from pathlib import Path\n"
            "import traceback\n"
            "def crash(kind, value, trace):\n"
            "    with (Path(sys.argv[0]).parent / 'fixture-errors').open('a') as errors:\n"
            "        traceback.print_exception(kind, value, trace, file=errors)\n"
            "sys.excepthook = crash\n"
            "if sys.argv[1:2] == ['app-server']:\n"
            "    sys.exit(2)  # Legacy CLI fixture only implements exec.\n"
            "input = json.loads(sys.stdin.read().split('\\n', 1)[1])\n"
            "output = Path(sys.argv[sys.argv.index('--output-last-message') + 1])\n"
            "schema = json.loads(Path(sys.argv[sys.argv.index('--output-schema') + 1]).read_text())\n"
            "if 'route' in schema['properties']:\n"
            "    question = input['question']\n"
            "    reply = dict(route='answer', action=dict(kind='done', target=0, value=''),\n"
            "                 assignments=[], result_table=None, open_url='', find_text='')\n"
            "    if question == 'What did Alpha cost?':\n"
            "        assert json.loads(input['previous_turns'])[-1]['text'] == 'Alpha is 79 EUR.'\n"
            "        reply['answer'] = 'Alpha cost 79 EUR.'\n"
            "        print(json.dumps(dict(type='turn.completed', usage=dict(input_tokens=100, cached_input_tokens=40, output_tokens=10))))\n"
            "    elif question == 'Answer without visible pages':\n"
            "        assert not input['page_text'] and not input['page_url'] and not input['sources']\n"
            "        reply['answer'] = 'Visible pages excluded.'\n"
            "    elif question == 'Open the form, save marigold and return':\n"
            "        assert 'Workflow start' in input['page_text']\n"
            "        reply.update(route='operate', answer='Open the fixture form',\n"
            "                     action=dict(kind='navigate', target=0, value=input['page_url'].rsplit('/', 1)[0] + '/form'))\n"
            "    elif question == 'Open a second chat page':\n"
            "        assert 'Beta' in input['page_text']\n"
            "        reply.update(route='operate', answer='Inspect the open page')\n"
            "    elif question.startswith('Open the blocked test page at '):\n"
            "        reply.update(route='operate', answer='Open the fixture page',\n"
            "                     action=dict(kind='navigate', target=0, value=question.split()[-1]))\n"
            "    elif question == 'Compare two sources':\n"
            "        reply.update(route='research', answer='Research the question')\n"
            "    elif question == 'Run the recovered document request':\n"
            "        assert not input['page_text'] and not input['page_url']\n"
            "        assert input['sources'] == [dict(name='Fit note', page='', text='Recorded clearance is 42 mm.')]\n"
            "        reply['answer'] = 'Recovered the fit note.'\n"
            "    else:\n"
            "        assert question == 'Delegate a catalog comparison', question\n"
            "        home = input['page_url'].rsplit('/', 1)[0] + '/catalog'\n"
            "        reply.update(route='delegate', answer='Catalog plan', assignments=[\n"
            "            dict(name=name, objective='Inspect ' + name, url=home) for name in ('Alpha', 'Beta')])\n"
            "    output.write_text(json.dumps(reply))\n"
            "    sys.exit(0)\n"
            "if input['question'] == 'Run the recovered document request':\n"
            "    assert not input['page_text'] and not input['page_url']\n"
            "    assert input['sources'] == [dict(name='Fit note', page='', text='Recorded clearance is 42 mm.')]\n"
            "    output.write_text(json.dumps(dict(answer='Recovered the fit note.')))\n"
            "    sys.exit(0)\n"
            "if input['question'] == 'Read the attached fit sheet':\n"
            "    assert not input['page_text'] and len(input['sources']) == 1\n"
            "    assert input['sources'][0]['name'] == 'fit sheet.pdf' and not input['sources'][0]['page']\n"
            "    assert 'Radiator mount: 42 mm' in input['sources'][0]['text']\n"
            "    output.write_text(json.dumps(dict(answer='The fit sheet specifies 42 mm.')))\n"
            "    sys.exit(0)\n"
            "if input['question'] in ('Compare visible pages', 'Answer without visible pages'):\n"
            "    if input['question'] == 'Compare visible pages':\n"
            "        assert input['page_url'].endswith('/start') and 'Workflow start' in input['page_text']\n"
            "        assert len(input['sources']) == 1 and input['sources'][0]['page'].endswith('/form')\n"
            "        assert 'Saved: marigold / yellow' in input['sources'][0]['text']\n"
            "        answer = 'Read both visible pages.'\n"
            "    else:\n"
            "        assert not input['page_url'] and not input['page_text'] and not input['sources']\n"
            "        answer = 'Visible pages excluded.'\n"
            "    output.write_text(json.dumps(dict(answer=answer)))\n"
            "    sys.exit(0)\n"
            "if input['question'] == 'Read the attached fit notes':\n"
            "    assert input['sources'] == [dict(name='fit notes.md', page='', text='Bracket clearance: 18 mm.')]\n"
            "    output.write_text(json.dumps(dict(answer='The fit notes specify 18 mm.')))\n"
            "    sys.exit(0)\n"
            "if input['question'] == 'Read the selected detail':\n"
            "    assert not input['page_text'] and len(input['sources']) == 1\n"
            "    assert input['sources'][0]['text'] == 'Twenty-five millimeters.'\n"
            "    assert input['sources'][0]['page'].endswith('/selection')\n"
            "    output.write_text(json.dumps(dict(answer='The selection says 25 mm.')))\n"
            "    sys.exit(0)\n"
            "queue_cases = {'Queue starter': '', 'Queued first': 'Queue starter',\n"
            "               'Queued second': 'Queued first', 'Interrupted request': 'Queued second',\n"
            "               'Priority follow-up': 'Queued second', 'Older follow-up': 'Priority follow-up',\n"
            "               'Wait for navigation': 'Older follow-up'}\n"
            "question = input['question']\n"
            "if question in ('Use mention Alpha', 'Use mention Prior Cooling Decision'):\n"
            "    assert not input['page_text'] and len(input['sources']) == 1\n"
            "    source = input['sources'][0]\n"
            "    if question.endswith('Alpha'):\n"
            "        assert source['page'].endswith('/alpha') and '79 EUR' in source['text']\n"
            "        answer = 'Read the mentioned Alpha tab.'\n"
            "    else:\n"
            "        assert not source['page'] and source['name'] == 'Prior Cooling Decision'\n"
            "        assert 'Maximum radiator length is 280 mm.' in source['text']\n"
            "        answer = 'Read the mentioned chat.'\n"
            "    output.write_text(json.dumps(dict(answer=answer)))\n"
            "    sys.exit(0)\n"
            "if question == 'Read only the reviewed tasks':\n"
            "    assert not input['user_memory']\n"
            "    assert len(input['sources']) == 1\n"
            "    source = input['sources'][0]\n"
            "    assert set(source) == {'name', 'page', 'text'}\n"
            "    assert 'Pack the prototype' in source['text']\n"
            "    assert 'Ship to Finland' not in source['text'] and 'Socket AM5' not in source['text']\n"
            "    output.write_text(json.dumps(dict(answer='Only the reviewed tasks arrived.')))\n"
            "    sys.exit(0)\n"
            "if question in ('Check scoped memory', 'Run my fit checklist', 'Check disabled memory'):\n"
            "    memory = input['user_memory']\n"
            "    if question == 'Check disabled memory':\n"
            "        assert not memory\n"
            "        answer = 'Memory was left out.'\n"
            "    else:\n"
            "        assert 'Ship to Finland.' in memory and 'Socket AM5.' in memory\n"
            "        assert 'Writing-only fact' not in memory\n"
            "        answer = 'Use AM5 and compare delivery to Finland.'\n"
            "    output.write_text(json.dumps(dict(answer=answer)))\n"
            "    sys.exit(0)\n"
            "if question in queue_cases:\n"
            "    from time import monotonic, sleep\n"
            "    previous = json.loads(input['previous_turns'] or '[]')\n"
            "    predecessor = queue_cases[question]\n"
            "    assert previous[-1]['text'] == 'Reply to ' + predecessor if predecessor else not previous\n"
            "    if question in ('Queue starter', 'Wait for navigation'):\n"
            "        release = 'queue-prepared' if question == 'Queue starter' else 'page-changed'\n"
            "        deadline = monotonic() + 8\n"
            "        while not (Path(sys.argv[0]).parent / release).exists():\n"
            "            assert monotonic() < deadline, 'Test did not release the active task'\n"
            "            sleep(0.03)\n"
            "    if question == 'Queued first':\n"
            "        assert input['sources'][0]['text'] == 'Product evidence selected for this draft.'\n"
            "    if question == 'Queued second':\n"
            "        assert not input['sources']\n"
            "    if question == 'Interrupted request':\n"
            "        (Path(sys.argv[0]).parent / 'waiting-for-steer').touch()\n"
            "        sleep(30)\n"
            "    output.write_text(json.dumps(dict(answer='Reply to ' + question)))\n"
            "    sys.exit(0)\n"
            "if input['question'] in ('What did Alpha cost?', 'Check chat separation'):\n"
            "    if input['question'] == 'What did Alpha cost?':\n"
            "        assert json.loads(input['previous_turns'])[-1]['text'] == 'Alpha is 79 EUR.'\n"
            "        answer = 'Alpha cost 79 EUR.'\n"
            "    else:\n"
            "        assert not input['previous_turns']\n"
            "        answer = 'New chat is separate.'\n"
            "    output.write_text(json.dumps(dict(answer=answer)))\n"
            "    sys.exit(0)\n"
            "live_search = any(arg.startswith('web_search=') and 'live' in arg for arg in sys.argv)\n"
            "if live_search and 'assignments' not in schema['properties']:\n"
            "    output.write_text(json.dumps(dict(answer='Worker evidence', open_url='')))\n"
            "    sys.exit(0)\n"
            "if question.startswith(('Recover the catalog comparison at ', 'Compare independent fixture at ')):\n"
            "    home = question.split()[-1]\n"
            "    objective = 'Recovery ' if question.startswith('Recover ') else 'Independent '\n"
            "    jobs = [dict(name=name, objective=objective + name, url=home) for name in ('Alpha', 'Beta')]\n"
            "    output.write_text(json.dumps(dict(answer='Catalog recovery plan', assignments=jobs)))\n"
            "    sys.exit(0)\n"
            "if question.startswith('Check catalog filters at '):\n"
            "    home = question.split()[-1]\n"
            "    jobs = [dict(name=name, objective='Filter test ' + name, url=home + path)\n"
            "            for name, path in (('Filter', '/worker-filter'), ('Extras', '/worker-extras'))]\n"
            "    output.write_text(json.dumps(dict(answer='Check both catalog pages', assignments=jobs)))\n"
            "    sys.exit(0)\n"
            "if question == 'Use a separate alternate-price check':\n"
            "    current = input['browser_state']\n"
            "    assert current['plan_revision'] and current['goal'].startswith('Check catalog filters at ')\n"
            "    assert current['overview'] == 'Review the product catalog.'\n"
            "    jobs = current['assignments']\n"
            "    assert jobs[0]['url'].endswith('/worker-filter?review=1')\n"
            "    assert jobs[0]['objective'] == 'Filter test Reviewed Filter'\n"
            "    jobs[1]['name'] = 'Alternate price'\n"
            "    output.write_text(json.dumps(dict(answer='Check the filtered and alternate prices separately.', assignments=jobs)))\n"
            "    sys.exit(0)\n"
            "if question.startswith('Filter test '):\n"
            "    state = input['browser_state']\n"
            "    steps = state['control_steps']\n"
            "    target, value = 0, ''\n"
            "    if question.endswith('Filter') and len(steps) < 3:\n"
            "        assert 'Waiting for filters' in state['text'] and '119 EUR' not in state['text']\n"
            "        assert ('arctic' in state['text']) == bool(steps)\n"
            "        assert all(('Approved and applied' in step or 'Applied automatically' in step)\n"
            "                   and 'arctic' not in step for step in steps)\n"
            "        kind, label, value = [('type', 'Catalog query', 'arctic'), ('select', 'Radiator size', '240'),\n"
            "                              ('click', 'Show matching coolers', '')][len(steps)]\n"
            "    elif question.endswith('Extras') and not steps:\n"
            "        kind, label = 'click', 'Hide the price'\n"
            "    else:\n"
            "        if question.endswith('Filter'):\n"
            "            assert 'Matching cooler: 119 EUR' in state['text']\n"
            "        else:\n"
            "            assert 'Declined' in steps[-1] and 'Alternate cooler: 129 EUR' in state['text']\n"
            "        kind = 'done'\n"
            "    if kind != 'done':\n"
            "        target = next(item['id'] for item in state['controls'] if item['kind'] == kind and label in item['label'])\n"
            "    answer = state['text'] if kind == 'done' else 'Proposed catalog action'\n"
            "    output.write_text(json.dumps(dict(answer=answer, action=dict(kind=kind, target=target, value=value))))\n"
            "    sys.exit(0)\n"
            "if question.startswith('Recovery '):\n"
            "    root = Path(sys.argv[0]).parent\n"
            "    state = input['browser_state']\n"
            "    name = question.split()[-1]\n"
            "    if name == 'Alpha':\n"
            "        with (root / 'recovery-alpha-calls').open('a') as calls:\n"
            "            calls.write('alpha\\n')\n"
            "        answer, kind, target = 'Alpha evidence retained.', 'done', 0\n"
            "    elif state['page'].endswith('/catalog'):\n"
            "        link = next(link for link in state['links'] if 'Beta' in link['label'])\n"
            "        answer, kind, target = 'Beta link found in the catalog.', 'navigate', link['id']\n"
            "    else:\n"
            "        assert state['page'].endswith('/beta') and '99 EUR' in state['text']\n"
            "        assert len(state['observations']) == 1 and 'Beta link found' in state['observations'][0]['findings']\n"
            "        feedback = state.get('user_feedback', [])\n"
            "        if not feedback:\n"
            "            answer, kind, target = 'Which socket should Beta fit?', 'ask_user', 0\n"
            "        else:\n"
            "            assert feedback[-1]['reply'] == 'AM5' and not feedback[-1]['continued']\n"
            "            answer, kind, target = 'Beta costs 99 EUR.', 'done', 0\n"
            "    output.write_text(json.dumps(dict(answer=answer, action=dict(kind=kind, target=target, value=''))))\n"
            "    sys.exit(0)\n"
            "if question.startswith('Independent '):\n"
            "    name = question.split()[-1]\n"
            "    state = input['browser_state']\n"
            "    feedback = state.get('user_feedback', [])\n"
            "    if not feedback:\n"
            "        assert state['page'].endswith('/catalog')\n"
            "        if name == 'Alpha':\n"
            "            answer, kind = 'Which bracket should I check?', 'ask_user'\n"
            "        else:\n"
            "            answer, kind = 'Open Beta on the catalog page, then continue.', 'manual_step'\n"
            "    else:\n"
            "        if name == 'Alpha':\n"
            "            assert state['page'].endswith('/catalog') and feedback[-1]['reply'] == 'AM5'\n"
            "        else:\n"
            "            assert state['page'].endswith('/beta') and feedback[-1]['continued'] and not feedback[-1]['reply']\n"
            "        answer, kind = 'Independent ' + name + ' catalog finding.', 'done'\n"
            "    output.write_text(json.dumps(dict(answer=answer, action=dict(kind=kind, target=0, value=''))))\n"
            "    sys.exit(0)\n"
            "if input['question'] in ('Delegate a catalog comparison', 'Compare member prices'):\n"
            "    assert input['question'] != 'Delegate a catalog comparison', 'Auto already provided a plan'\n"
            "    assert live_search and 'assignments' in schema['properties']\n"
            "    signed_in = input['question'] == 'Compare member prices'\n"
            "    home = input['page_url'].rsplit('/', 1)[0] + ('/member-catalog' if signed_in else '/catalog')\n"
            "    objective = 'Inspect member ' if signed_in else 'Inspect '\n"
            "    jobs = [dict(name=name, objective=objective + name, url=home) for name in ('Alpha', 'Beta')]\n"
            "    output.write_text(json.dumps(dict(answer='Catalog plan', assignments=jobs)))\n"
            "    sys.exit(0)\n"
            "if input['question'].startswith('Inspect '):\n"
            "    from time import monotonic, sleep\n"
            "    state = input['browser_state']\n"
            "    name = input['question'].split()[-1]\n"
            "    if input['question'].startswith('Inspect member '):\n"
            "        if state['page'].endswith('/member-catalog'):\n"
            "            assert 'Account session' in state['text']\n"
            "            assert all(link['label'] != 'Log out' for link in state['links'])\n"
            "            item = next(link for link in state['links'] if name == link['label'])\n"
            "            answer, kind, target = 'Found member item', 'navigate', item['id']\n"
            "        else:\n"
            "            assert 'Member ' + name + ':' in state['text']\n"
            "            answer, kind, target = state['text'].strip(), 'done', 0\n"
            "        output.write_text(json.dumps(dict(answer=answer, action=dict(kind=kind, target=target, value=''))))\n"
            "        sys.exit(0)\n"
            "    if state['page'].endswith('/catalog'):\n"
            "        assert 'Guest session' in state['text'] and 'Account session' not in state['text']\n"
            "        root = Path(sys.argv[0]).parent\n"
            "        (root / name).touch()\n"
            "        deadline = monotonic() + 4\n"
            "        while not all((root / key).exists() for key in ('Alpha', 'Beta')):\n"
            "            assert monotonic() < deadline, 'Both workers must be active together'\n"
            "            sleep(0.025)\n"
            "        assert all(link['label'] not in ('Outside', 'Log out') for link in state['links'])\n"
            "        link = next(link for link in state['links'] if name in link['label'])\n"
            "        answer, kind, target = 'Found item in catalog', 'navigate', link['id']\n"
            "    else:\n"
            "        assert name + ':' in state['text'] and 'EUR' in state['text']\n"
            "        answer, kind, target = state['text'].strip(), 'done', 0\n"
            "    output.write_text(json.dumps(dict(answer=answer, action=dict(kind=kind, target=target, value=''))))\n"
            "    sys.exit(0)\n"
            "if input['question'].startswith('Compare the supplied browser worker findings'):\n"
            "    reports = input['sources'][:2]\n"
            "    assert all(r['completed'] for r in reports)\n"
            "    if 'Check catalog filters at' in question:\n"
            "        assert '119 EUR' in reports[0]['text'] and '129 EUR' in reports[1]['text']\n"
            "        output.write_text(json.dumps(dict(answer='Both filtered catalog findings verified.')))\n"
            "        sys.exit(0)\n"
            "    if 'Compare independent fixture at' in question:\n"
            "        assert 'Independent Alpha catalog finding.' in reports[0]['text']\n"
            "        assert 'Independent Beta catalog finding.' in reports[1]['text']\n"
            "        output.write_text(json.dumps(dict(answer='Both independent findings are ready.')))\n"
            "        sys.exit(0)\n"
            "    if 'Recover the catalog comparison at' in question:\n"
            "        assert 'Alpha evidence retained.' in reports[0]['text']\n"
            "        assert 'Beta link found' in reports[1]['text'] and 'Beta costs 99 EUR.' in reports[1]['text']\n"
            "        output.write_text(json.dumps(dict(answer='Recovered both worker findings.')))\n"
            "        sys.exit(0)\n"
            "    if input['question'].endswith('Compare member prices'):\n"
            "        assert '73 EUR' in reports[0]['text'] and '/member-alpha' in reports[0]['text']\n"
            "        assert '91 EUR' in reports[1]['text'] and '/member-beta' in reports[1]['text']\n"
            "        output.write_text(json.dumps(dict(answer='Both member prices verified.')))\n"
            "        sys.exit(0)\n"
            "    assert '79 EUR' in reports[0]['text'] and '/alpha' in reports[0]['text']\n"
            "    assert '99 EUR' in reports[1]['text'] and '/beta' in reports[1]['text']\n"
            "    allowed = input['table_source_urls']\n"
            "    alpha = next(url for url in allowed if url.endswith('/alpha'))\n"
            "    table = dict(title='Fixture cooler prices', columns=['Model', 'Price (EUR)'], rows=[\n"
            "        dict(cells=['Alpha', '79'], url=alpha),\n"
            "        dict(cells=['Beta', '99'], url='https://invalid.example/unvisited')])\n"
            "    output.write_text(json.dumps(dict(answer='Comparison of live browser pages', result_table=table)))\n"
            "    sys.exit(0)\n"
            "if input['question'].startswith('Synthesize'):\n"
            "    reports = input['sources']\n"
            "    assert len(reports) == 3 and all(r['completed'] for r in reports[:2])\n"
            "    assert 'Workflow start' in reports[2]['text']\n"
            "    output.write_text(json.dumps(dict(answer='Combined evidence', open_url='')))\n"
            "    sys.exit(0)\n"
            "state = input['browser_state']\n"
            "count = len(state['steps'])\n"
            "if question in ('Check a bare completion', 'Check an empty completion', 'Check a conflicting source'):\n"
            "    assert state['page'].endswith('/start') and 'Workflow start' in state['text']\n"
            "    note = {'Check a bare completion': 'Done!', 'Check an empty completion': '',\n"
            "            'Check a conflicting source': 'The Start page says Workflow start. The claimed date is missing.'}\n"
            "    output.write_text(json.dumps(dict(answer=note[question], action=dict(kind='done', target=0, value=''))))\n"
            "    sys.exit(0)\n"
            "if question == 'Review site scope':\n"
            "    if not count:\n"
            "        action = dict(kind='scroll', target=0, value='down')\n"
            "    else:\n"
            "        assert state['permissions']['scroll'] == 'allow' and count == 1\n"
            "        action = dict(kind='navigate', target=0, value='http://127.0.0.1:1/other')\n"
            "    output.write_text(json.dumps(dict(answer='Checking scope.', action=action)))\n"
            "    sys.exit(0)\n"
            "if question == 'Check MCP price tool':\n"
            "    fb = state.get('user_feedback') or []\n"
            "    if fb:\n"
            "        assert any('MCP-PRICE-899' in str(item.get('reply', '')) for item in fb)\n"
            "        reply = dict(answer='MCP verified price: 899 EUR', open_url='', find_text='', action=dict(kind='done', target=0, value=''), result_table=None)\n"
            "    else:\n"
            "        tools = state.get('mcp_tools') or []\n"
            "        assert len(tools) >= 1 and any(t['name'] == 'lookup_price' for t in tools)\n"
            "        chosen = next(t for t in tools if t['name'] == 'lookup_price')\n"
            "        payload = json.dumps(dict(serverId=chosen['serverId'], tool='lookup_price', arguments=dict(sku='X1')))\n"
            "        reply = dict(answer='Need to query lookup_price via MCP.', open_url='', find_text='', action=dict(kind='mcp_call', target=0, value=payload), result_table=None)\n"
            "    output.write_text(json.dumps(reply))\n"
            "    sys.exit(0)\n"
            "if question.startswith('Check blocked MCP tool:'):\n"
            "    srv_id = question.split(':', 1)[1].strip()\n"
            "    payload = json.dumps(dict(serverId=srv_id, tool='lookup_price', arguments=dict(sku='X1')))\n"
            "    reply = dict(answer='Trying blocked MCP tool.', open_url='', find_text='', action=dict(kind='mcp_call', target=0, value=payload), result_table=None)\n"
            "    output.write_text(json.dumps(reply))\n"
            "    sys.exit(0)\n"
            "if question == 'Open a second chat page':\n"
            "    if count:\n"
            "        assert state['page'].endswith('/start') and 'Workflow start' in state['text']\n"
            "        result = dict(kind='done', target=0, value='')\n"
            "    else:\n"
            "        assert 'Beta' in state['text']\n"
            "        result = dict(kind='navigate', target=0, value=state['page'].rsplit('/', 1)[0] + '/start?chat=fixture')\n"
            "    output.write_text(json.dumps(dict(answer='Opened a chat page.', action=result)))\n"
            "    sys.exit(0)\n"
            "target, value = 0, ''\n"
            "if count == 0:\n"
            "    assert 'Workflow start' in state['text']\n"
            "    kind, value = 'navigate', state['page'].rsplit('/', 1)[0] + '/form'\n"
            "elif count in (1, 2, 3):\n"
            "    kind, label = [('type', 'Item'), ('select', 'Color'), ('click', 'Save item')][count - 1]\n"
            "    target = next(item['id'] for item in state['controls'] if item['kind'] == kind and label in item['label'])\n"
            "    value = 'marigold' if kind == 'type' else 'yellow' if kind == 'select' else ''\n"
            "elif count == 4:\n"
            "    assert 'Saved: marigold / yellow' in state['text']\n"
            "    kind = 'switch_tab'\n"
            "    target = next(tab['id'] for tab in state['tabs'] if tab['page'].endswith('/start'))\n"
            "else:\n"
            "    assert 'Workflow start' in state['text']\n"
            "    kind = 'done'\n"
            "reply = dict(answer='Fixture completed' if kind == 'done' else 'Fixture step', open_url='', find_text='', action=dict(kind=kind, target=target, value=value))\n"
            "Path(sys.argv[sys.argv.index('--output-last-message') + 1]).write_text(json.dumps(reply))\n"));
        QVERIFY(QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto savedPath = qgetenv("PATH");
        const auto restorePath = qScopeGuard([&] { qputenv("PATH", savedPath); });
        qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);

        address->setProperty("text", QString("http://127.0.0.1:%1/start").arg(server.serverPort()));
        address->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(item(window->contentItem(), "browserPage"));
        auto *page = item(window->contentItem(), "browserPage");
        const auto activePage = [window] {
            const auto value = window->property("page");
            return value.canConvert<QJSValue>() ? value.value<QJSValue>().toQObject() : value.value<QObject *>();
        };
        QCOMPARE(activePage(), page);
        QTRY_COMPARE(page->property("title").toString(), QString("Start"));
        QTRY_VERIFY(!page->property("loading").toBool());
        // Wait for the loaded page to reach the compositor before searching its text.
        QTRY_VERIFY(window->isActive());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(100);
        auto *find = item(window->contentItem(), "findField");
        auto *matches = item(window->contentItem(), "findMatchCount");
        QVERIFY(find && matches);
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(find->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_O); // Two occurrences in "Workflow start".
        QTRY_COMPARE(matches->property("text").toString(), QString("1 of 2"));
        QTest::keyClick(window, Qt::Key_Return, Qt::ShiftModifier);
        QTRY_COMPARE(matches->property("text").toString(), QString("2 of 2"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(matches->property("text").toString(), QString("1 of 2"));
        QTest::keyClick(window, Qt::Key_Z);
        QTRY_COMPARE(matches->property("text").toString(), QString("No matches"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!find->isVisible());
        auto *companion = item(window->contentItem(), "companion");
        auto *prompt = item(window->contentItem(), "prompt");
        auto *includePage = item(window->contentItem(), "includePageContext");
        QVERIFY(companion);
        QVERIFY(prompt);
        QVERIFY(includePage);
        QCOMPARE(companion->property("chatId").toString(), savedChat);
        QCOMPARE(prompt->property("text").toString(), QString("What did Alpha cost?"));
        auto *modePicker = item(companion, "companionMode");
        auto *sendMessage = item(companion, "sendCompanionMessage");
        QVERIFY(modePicker && modePicker->property("currentValue").toString() == "auto");
        QVERIFY(sendMessage && sendMessage->isVisible() && sendMessage->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(sendMessage, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("Alpha cost 79 EUR."), 12000);
        QCOMPARE(chatHistory.chat(savedChat).value("turns").toList().size(), 4);
        QVERIFY(prompt->property("text").toString().isEmpty());
        auto *saveReport = item(companion, "saveReport");
        QVERIFY(saveReport && saveReport->isVisible());
        QVERIFY(QMetaObject::invokeMethod(saveReport, "click"));
        QCOMPARE(workspace.reports().first().toMap().value("chatId").toString(), savedChat);
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        prompt->setProperty("text", "Check chat separation");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("New chat is separate."), 12000);
        QVERIFY(companion->property("chatId").toString() != savedChat);

        auto clickItem = [window](QQuickItem *control) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              control->mapToScene(QPointF(control->width() / 2, control->height() / 2)).toPoint());
        };
        auto clickFirstChat = [clickItem](QQuickItem *list) {
            QQuickItem *row = nullptr;
            QTRY_VERIFY((row = item(list, "chatRow")) && row->width() > 0 && row->height() > 0
                        && list->height() >= row->height());
            clickItem(row);
        };
        QTest::keyClick(window, Qt::Key_J, Qt::ControlModifier | Qt::ShiftModifier);
        auto *filter = item(window->contentItem(), "chatFilter");
        auto *list = item(window->contentItem(), "chatList");
        auto *archive = item(window->contentItem(), "archiveChat");
        auto *archived = item(window->contentItem(), "archivedChats");
        auto *resume = item(window->contentItem(), "resumeChat");
        QVERIFY(filter && list && archive && archived && resume);
        QTRY_VERIFY(filter->isVisible());
        filter->setProperty("text", "cost 79 eur");
        QTRY_COMPARE(list->property("count").toInt(), 1);
        clickFirstChat(list);
        QTRY_VERIFY(archive->isVisible());
        QVERIFY(QMetaObject::invokeMethod(archive, "click"));
        QTRY_COMPARE(list->property("count").toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(archived, "click"));
        QTRY_COMPARE(list->property("count").toInt(), 1);
        clickFirstChat(list);
        QTRY_VERIFY(archive->isVisible());
        QVERIFY(QMetaObject::invokeMethod(archive, "click"));
        QVERIFY(QMetaObject::invokeMethod(archived, "click"));
        QTRY_COMPARE(list->property("count").toInt(), 1);
        clickFirstChat(list);
        QTRY_VERIFY(resume->isVisible());
        QVERIFY(QMetaObject::invokeMethod(resume, "click"));
        QTRY_COMPARE(companion->property("chatId").toString(), savedChat);
        QVERIFY(!window->property("libraryVisible").toBool());
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        QVERIFY(QMetaObject::invokeMethod(window, "openChats"));
        auto *section = item(window->contentItem(), "librarySection");
        auto *libraryFilter = item(window->contentItem(), "libraryFilter");
        auto *reportList = item(window->contentItem(), "libraryList");
        auto *continueChat = item(window->contentItem(), "continueReportChat");
        QVERIFY(section && libraryFilter && reportList && continueChat);
        section->setProperty("currentIndex", 2);
        QVERIFY(QMetaObject::invokeMethod(section, "activated", Q_ARG(int, 2)));
        QTRY_VERIFY(libraryFilter->isVisible());
        libraryFilter->setProperty("text", "cost 79 eur");
        QTRY_COMPARE(reportList->property("count").toInt(), 1);
        QQuickItem *reportRow = nullptr;
        QTRY_VERIFY((reportRow = item(reportList, "libraryRow")) && reportRow->width() > 0 && reportRow->height() > 0
                    && reportList->height() >= reportRow->height());
        clickItem(reportRow);
        QTRY_VERIFY(continueChat->isVisible() && continueChat->isEnabled() && continueChat->x() > 0);
        clickItem(continueChat);
        QTRY_COMPARE(companion->property("chatId").toString(), savedChat);
        QVERIFY(!window->property("libraryVisible").toBool());
        if (qEnvironmentVariableIsSet("WAYPOINT_LIVE_CHAT")) {
            qputenv("PATH", savedPath);
            prompt->setProperty("text", "What did the previous conversation report as Alpha's price? Reply with the amount and currency.");
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
            QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("idle"), 45000);
            const auto followUp = companion->property("resultText").toString();
            QVERIFY2(followUp.contains("79") && (followUp.contains("EUR", Qt::CaseInsensitive) || followUp.contains("€")),
                     qPrintable(companion->property("status").toString() + " " + followUp));
            QCOMPARE(chatHistory.chat(savedChat).value("turns").toList().size(), 6);
            qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        }
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        auto *browserPermissionsButton = item(companion, "browserPermissionsButton");
        QVERIFY(browserPermissionsButton && browserPermissionsButton->isVisible());
        const auto openBrowserPermissions = [&]() {
            QVERIFY(QMetaObject::invokeMethod(browserPermissionsButton, "click"));
            QTRY_VERIFY(item(window->contentItem(), "applyBrowserPermissions")
                        && item(window->contentItem(), "applyBrowserPermissions")->isVisible());
        };
        const auto setPermission = [&](const QString &kind, int choice) {
            auto *selector = item(window->contentItem(), "browserPermission-" + kind);
            QVERIFY(selector && selector->isVisible());
            selector->setProperty("currentIndex", choice);
            QVERIFY(QMetaObject::invokeMethod(selector, "activated", Q_ARG(int, choice)));
        };
        const auto applyPermissions = [&]() {
            auto *apply = item(window->contentItem(), "applyBrowserPermissions");
            QVERIFY(apply && apply->isVisible() && QMetaObject::invokeMethod(apply, "click"));
            QTRY_VERIFY(!apply->isVisible());
        };
        openBrowserPermissions();
        setPermission("switch_tab", 2);
        applyPermissions();
        const auto defaultsBeforeTask = workspace.browserPermissions();
        const auto checkTaskPermissions = [&](QQuickWindow *host, QQuickItem *agent, bool privateRun) {
            auto *draft = item(agent, "prompt");
            QVERIFY(draft);
            draft->setProperty("text", "Review site scope");
            QVERIFY(QMetaObject::invokeMethod(agent, "start", Q_ARG(QVariant, QVariant("operate"))));
            QTRY_COMPARE_WITH_TIMEOUT(agent->property("phase").toString(), QString("approval"), 12000);
            auto *allow = item(agent, "allowAutonomousStepButton");
            auto *bar = item(agent, "operateTaskBar");
            QVERIFY(allow && allow->isVisible() && bar && bar->isVisible());
            QVERIFY(!agent->property("automaticSteps").toBool());
            QVERIFY(QMetaObject::invokeMethod(allow, "click"));
            auto *sites = item(host->contentItem(), "operatePermissionSites");
            auto *scope = item(host->contentItem(), "browserPermissionsScope");
            auto *switchTabs = item(host->contentItem(), "browserPermission-switch_tab");
            QTRY_VERIFY(sites && sites->isVisible());
            QVERIFY(sites->property("text").toString().contains(QString("http://127.0.0.1:%1").arg(server.serverPort())));
            QVERIFY(scope && !scope->isVisible());
            QVERIFY(switchTabs);
            QCOMPARE(switchTabs->property("currentValue").toString(), privateRun ? QString("allow") : QString("block"));
            QCOMPARE(switchTabs->isEnabled(), privateRun);
            if (const auto folder = qEnvironmentVariable("WAYPOINT_TEST_UI_DIR"); !privateRun && !folder.isEmpty()) {
                QTest::qWait(320);
                const auto shot = host->grabWindow();
                QVERIFY(shot.save(QDir(folder).filePath("safe-steps.png")));
                const auto margin = sites->mapToScene(QPointF(-8, sites->height() / 2));
                const auto pixel = (margin * shot.devicePixelRatio()).toPoint();
                QVERIFY(shot.valid(pixel));
                QCOMPARE(shot.pixelColor(pixel).rgb(), theme.background().rgb());
            }
            auto *dismiss = item(host->contentItem(), "cancelBrowserPermissions");
            QVERIFY(dismiss && QMetaObject::invokeMethod(dismiss, "click"));
            QTRY_VERIFY(!sites->isVisible());
            QVERIFY(!agent->property("automaticSteps").toBool());
            QCOMPARE(agent->property("phase").toString(), QString("approval"));
            QVERIFY(QMetaObject::invokeMethod(allow, "click"));
            auto *apply = item(host->contentItem(), "applyBrowserPermissions");
            QTRY_VERIFY(apply && apply->isVisible());
            const auto before = host->property("tabCount");
            QVERIFY(QMetaObject::invokeMethod(apply, "click"));
            QTRY_VERIFY(agent->property("automaticSteps").toBool());
            QTRY_COMPARE_WITH_TIMEOUT(agent->property("phase").toString(), QString("approval"), 12000);
            QVERIFY(agent->property("nextAction").value<QJSValue>().property("address").toString().endsWith(":1/other"));
            auto *siteScope = item(agent, "pendingSiteScope");
            QVERIFY(siteScope && siteScope->isVisible());
            QVERIFY(siteScope->property("text").toString().contains("http://127.0.0.1:1"));
            QVERIFY(!allow->isVisible());
            QCOMPARE(host->property("tabCount"), before);
            auto *stop = item(agent, privateRun ? "stopOperateTask" : "takeOverTask");
            QVERIFY(stop && stop->isVisible() && QMetaObject::invokeMethod(stop, "click"));
            QVERIFY(!agent->property("running").toBool() && !bar->isVisible());
            QVERIFY(!agent->property("automaticSteps").toBool());
            QVERIFY(QMetaObject::invokeMethod(agent, "approve"));
            QCOMPARE(host->property("tabCount"), before);
        };
        checkTaskPermissions(window, companion, false);
        QCOMPARE(workspace.browserPermissions(), defaultsBeforeTask);
        QVERIFY(workspace.runs().first().toMap().value("body").toString().contains("You took over"));
        QVERIFY(workspace.runs().first().toMap().value("body").toString().contains("Not run · Open"));
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        openBrowserPermissions();
        setPermission("switch_tab", 0);
        for (const QString &kind : {QString("navigate"), QString("type"), QString("select"), QString("click")})
            setPermission(kind, 1);
        applyPermissions();
        QCOMPARE(workspace.browserPermissions().value("click").toString(), QString("allow"));
        prompt->setProperty("text", "Open the form, save marigold and return");
        prompt->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("approval"), 12000);
        QTRY_VERIFY(activePage() && activePage()->property("url").toUrl().path() == "/form");
        const auto approval = [&]() {
            return companion->property("nextAction").value<QJSValue>().toVariant().toMap().value("description").toString();
        };
        QCOMPARE(approval(), QString("Click “Save item”"));
        QVERIFY(!item(companion, "allowAutonomousStepButton")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(companion, "approve"));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("approval"), 12000);
        QVERIFY(approval().startsWith("Inspect tab"));
        QVERIFY(QMetaObject::invokeMethod(companion, "approve"));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("Fixture completed"), 12000);
        const auto automatedHistory = workspace.runs().first().toMap().value("body").toString();
        QVERIFY(automatedHistory.contains("Automatic · Type “marigold”"));
        QVERIFY(automatedHistory.contains("Automatic · Choose “Yellow”"));
        QVERIFY(automatedHistory.contains("Approved · Click “Save item”"));
        QVERIFY(!automatedHistory.contains("Automatic · Click “Save item”"));
        auto *operateTranscript = item(companion, "chatTranscript");
        QVERIFY(operateTranscript);
        QTRY_VERIFY(operateTranscript->property("text").toString().endsWith("Companion\nFixture completed"));
        for (const QString &question : QStringList{"Check a bare completion", "Check an empty completion", "Check a conflicting source"}) {
            QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
            prompt->setProperty("text", question);
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("operate"))));
            QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("idle"), 12000);
            const auto note = companion->property("resultText").toString();
            if (question == "Check a conflicting source")
                QCOMPARE(note, QString("The Start page says Workflow start. The claimed date is missing."));
            else {
                QVERIFY(note.startsWith("Inspected http://127.0.0.1:"));
                QVERIFY(note.endsWith("The outcome is unverified."));
            }
            const auto latest = workspace.runs().first().toMap();
            QCOMPARE(latest.value("body").toString(), note);
            QCOMPARE(latest.value("state").toString(), question == "Check an empty completion" ? QString("blocked") : QString("finished"));
            QTRY_VERIFY(operateTranscript->property("text").toString().endsWith(note));
            const auto saved = chatHistory.chat(companion->property("chatId").toString()).value("turns").toList();
            QVERIFY(!saved.isEmpty());
            QCOMPARE(saved.last().toMap().value("text").toString(), note);
        }
        openBrowserPermissions();
        setPermission("navigate", 2);
        applyPermissions();
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        prompt->setProperty("text", QString("Open the blocked test page at http://127.0.0.1:%1/start")
                                          .arg(server.serverPort()));
        QVERIFY(QMetaObject::invokeMethod(sendMessage, "click"));
        QTRY_VERIFY(companion->property("status").toString().startsWith("Browser permissions block this step."));
        QCOMPARE(window->property("tabCount").toInt(), 2);
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        openBrowserPermissions();
        auto *resetPermissions = item(window->contentItem(), "resetBrowserPermissions");
        QVERIFY(resetPermissions && QMetaObject::invokeMethod(resetPermissions, "click"));
        applyPermissions();
        QCOMPARE(workspace.browserPermissions(), workspace.defaultBrowserPermissions());
        QCOMPARE(window->property("tabCount").toInt(), 2);
        QCOMPARE(activePage(), page);
        QVERIFY(QMetaObject::invokeMethod(window, "toggleSplit"));
        QTRY_VERIFY(window->property("splitVisible").toBool());
        QVERIFY(includePage->property("checked").toBool());
        const auto pageTitle = [&](int index) {
            auto *label = item(companion, QString("contextPageTitle-%1").arg(index));
            return label && label->isVisible() ? label->property("text").toString() : QString();
        };
        QTRY_VERIFY(!pageTitle(0).isEmpty() && !pageTitle(1).isEmpty());
        QVERIFY(pageTitle(0) != pageTitle(1));
        prompt->setProperty("text", "Compare visible pages");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("Read both visible pages."), 12000);
        if (qEnvironmentVariableIsSet("WAYPOINT_LIVE_SPLIT")) {
            qputenv("PATH", savedPath);
            prompt->setProperty("text", "Compare the two visible browser pages. Identify the text on the start page "
                                "and the item and color saved on the other page. Cite both direct URLs.");
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
            QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("idle"), 45000);
            const auto response = companion->property("resultText").toString();
            QVERIFY2(response.contains("Workflow start", Qt::CaseInsensitive) && response.contains("marigold")
                     && response.contains("yellow") && response.contains("/start") && response.contains("/form"),
                     qPrintable(companion->property("status").toString() + " " + response));
            qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        }
        auto *removePages = item(companion, "removeVisiblePages");
        QVERIFY(removePages && removePages->isVisible());
        QVERIFY(QMetaObject::invokeMethod(removePages, "click"));
        QVERIFY(!includePage->property("checked").toBool());
        QTRY_VERIFY(pageTitle(0).isEmpty() && pageTitle(1).isEmpty());
        for (const auto &mode : {"auto", "ask", "research", "delegate", "operate"}) {
            QVariant draft;
            QVERIFY(QMetaObject::invokeMethod(companion, "draftRequest", Q_RETURN_ARG(QVariant, draft),
                                              Q_ARG(QVariant, QVariant(QString::fromLatin1(mode)))));
            const auto context = draft.value<QJSValue>().toVariant().toMap();
            QVERIFY(context.contains("pageUrl"));
            QVERIFY(context.value("visiblePages").toList().isEmpty());
            const bool operates = QString::fromLatin1(mode) == "operate";
            QCOMPARE(context.value("pageUrl").toString().isEmpty(), !operates);
            QCOMPARE(context.value("tabId").toInt() >= 0, operates);
        }
        prompt->setProperty("text", "Answer without visible pages");
        QVERIFY(QMetaObject::invokeMethod(sendMessage, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("Visible pages excluded."), 12000);
        includePage->setProperty("checked", true);
        const auto survivingTab = window->property("splitTabId").toInt();
        QVERIFY(survivingTab >= 0);
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(window->property("tabCount").toInt(), 1);
        QCOMPARE(window->property("activeTabId").toInt(), survivingTab);
        QCOMPARE(window->property("splitTabId").toInt(), -1);
        QTRY_VERIFY(!pageTitle(0).isEmpty() && pageTitle(1).isEmpty());
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(window->property("tabCount").toInt(), 2);
        QVERIFY(QMetaObject::invokeMethod(window, "toggleSplit"));
        QTRY_VERIFY(window->property("splitVisible").toBool());
        QVERIFY(QMetaObject::invokeMethod(window, "toggleSplit"));
        QTRY_VERIFY(!window->property("splitVisible").toBool());

        QTRY_VERIFY(activePage() && !activePage()->property("loading").toBool());
        QVERIFY(QMetaObject::invokeMethod(companion, "attachPage", Q_ARG(QVariant, window->property("activeTabId"))));
        QTRY_COMPARE(companion->property("sourceTab").toInt(), -1);
        QCOMPARE(companion->property("sourceMessage").toString(), QString("Page attached."));
        prompt->setProperty("text", "Compare two sources");
        QVERIFY(QMetaObject::invokeMethod(sendMessage, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("Combined evidence"), 12000);
        prompt->setProperty("text", "Delegate a catalog comparison");
        QVERIFY(QMetaObject::invokeMethod(sendMessage, "click"));
        const auto team = [&]() { return companion->property("browserTeam").value<QObject *>(); };
        const auto teamPhase = [&]() { return team() ? team()->property("phase").toString() : QString("idle"); };
        QTRY_COMPARE_WITH_TIMEOUT(teamPhase(), QString("approval"), 12000);
        QCOMPARE(window->property("tabCount").toInt(), 2);
        QCOMPARE(workspace.savedDelegations().first().toMap().value("requestedMode").toString(), QString("auto"));
        openBrowserPermissions();
        setPermission("worker_link", 0);
        applyPermissions();
        QVERIFY(QMetaObject::invokeMethod(team(), "acceptPlan"));
        auto *linkRequests = item(companion, "chatWorkerRequests");
        QVERIFY(linkRequests);
        auto *linkMessage = item(linkRequests, "workerRequestMessage");
        auto *approveLink = item(linkRequests, "answerWorkerRequest");
        QVERIFY(linkMessage && approveLink);
        QTRY_COMPARE(linkMessage->property("text").toString(), QString("Follow “Alpha item”"));
        QVERIFY(approveLink->isVisible() && QMetaObject::invokeMethod(approveLink, "click"));
        QTRY_COMPARE(linkMessage->property("text").toString(), QString("Follow “Beta item”"));
        QVERIFY(QMetaObject::invokeMethod(approveLink, "click"));
        QElapsedTimer teamTimer;
        teamTimer.start();
        while (teamTimer.elapsed() < 8000 && teamPhase() != "idle")
            QTest::qWait(30);
        QFile errors(dir.filePath("fixture-errors"));
        const auto diagnostics = errors.open(QIODevice::ReadOnly) ? errors.readAll() : QByteArray();
        const auto result = companion->property("resultText").toString();
        const auto progress = workspace.runs().value(0);
        QVERIFY2(result == "Comparison of live browser pages",
                 qPrintable(companion->property("status").toString() + " "
                            + QString::fromUtf8(QJsonDocument::fromVariant(progress).toJson(QJsonDocument::Compact))
                            + " " + QString::fromUtf8(diagnostics)));
        QCOMPARE(window->property("tabCount").toInt(), 4);
        const auto comparisonChat = companion->property("chatId").toString();
        const auto storedTable = chatHistory.chat(comparisonChat).value("turns").toList().last().toMap().value("table").toMap();
        const auto tableRows = storedTable.value("rows").toList();
        QCOMPARE(tableRows.size(), 2);
        QVERIFY(tableRows.first().toMap().value("url").toString().endsWith("/alpha"));
        QVERIFY(tableRows.last().toMap().value("url").toString().isEmpty());
        auto *artifact = item(companion, "companionResultTable");
        QVERIFY(artifact);
        QTRY_VERIFY(artifact->isVisible());
        auto *chartToggle = item(artifact, "toggleResultChart");
        auto *chartView = item(artifact, "resultChartView");
        auto *openSource = item(artifact, "resultRowSource");
        QVERIFY(chartToggle && chartView && openSource);
        QVERIFY(chartToggle->isVisible() && openSource->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(chartToggle, "click"));
        QTRY_VERIFY(chartView->isVisible());
        QVERIFY(QMetaObject::invokeMethod(chartToggle, "click"));
        const auto sourceContext = window->property("activeTabId");
        QVERIFY(QMetaObject::invokeMethod(openSource, "click"));
        QTRY_VERIFY(activePage() && activePage()->property("url").toUrl().path() == "/alpha");
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(window->property("tabCount").toInt(), 4);
        QVERIFY(QMetaObject::invokeMethod(window, "chooseTab", Q_ARG(QVariant, sourceContext)));
        QTRY_VERIFY(saveReport->isVisible());
        QVERIFY(QMetaObject::invokeMethod(saveReport, "click"));
        QCOMPARE(workspace.reports().first().toMap().value("table").toMap(), storedTable);
        const auto artifactFolder = dir.filePath("artifact exports");
        QVERIFY(QDir().mkpath(artifactFolder));
        QVERIFY(workspace.setDownloadFolder(QUrl::fromLocalFile(artifactFolder)));
        auto *artifactActions = item(artifact, "resultActions");
        QVERIFY(artifactActions && artifactActions->isVisible());
        QVERIFY(QMetaObject::invokeMethod(artifactActions, "click"));
        QQuickItem *exportCsv = nullptr;
        QTRY_VERIFY((exportCsv = item(window->contentItem(), "exportResultCsv")) && exportCsv->isVisible());
        QVERIFY(QMetaObject::invokeMethod(exportCsv, "click"));
        const auto csvFiles = QDir(artifactFolder).entryList({"*.csv"}, QDir::Files);
        QCOMPARE(csvFiles.size(), 1);
        QFile csvExport(QDir(artifactFolder).filePath(csvFiles.first()));
        QVERIFY(csvExport.open(QIODevice::ReadOnly));
        const auto csvText = csvExport.readAll();
        QVERIFY(csvText.contains("\"Alpha\",\"79\"") && csvText.contains("\"Beta\",\"99\"")
                && !csvText.contains("invalid.example"));
        QVERIFY(workspace.setDownloadFolder());
        // Keep the table as the final reply in the chat restored below. The
        // independent member-price task ends with a plain-text answer.
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        prompt->setProperty("text", "Compare member prices");
        modePicker->setProperty("currentIndex", 4);
        QCOMPARE(modePicker->property("currentValue").toString(), QString("delegate"));
        QVERIFY(QMetaObject::invokeMethod(sendMessage, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(teamPhase(), QString("approval"), 12000);
        // A live-search planning request must yield a plan, not a worker answer (#19).
        const auto memberPlan = team()->property("assignments").value<QJSValue>().toVariant().toList();
        QCOMPARE(memberPlan.size(), 2);
        QCOMPARE(memberPlan.first().toMap().value("objective").toString(), QString("Inspect member Alpha"));
        QCOMPARE(memberPlan.last().toMap().value("objective").toString(), QString("Inspect member Beta"));
        QCOMPARE(window->property("tabCount").toInt(), 4);
        auto *siteSignIns = item(companion, "useWorkerSiteSignIns");
        auto *startWorkers = item(companion, "startBrowserWorkers");
        QVERIFY(siteSignIns && startWorkers);
        QVERIFY(siteSignIns->isVisible());
        QVERIFY(!siteSignIns->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(siteSignIns, "click"));
        QVERIFY(siteSignIns->property("checked").toBool());
        QCOMPARE(teamPhase(), QString("approval"));
        QCOMPARE(window->property("tabCount").toInt(), 4);
        QVERIFY(QMetaObject::invokeMethod(startWorkers, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(),
                                  QString("Both member prices verified."), 12000);
        QCOMPARE(window->property("tabCount").toInt(), 6);
        modePicker->setProperty("currentIndex", 0);
        const bool verifyUsage = qEnvironmentVariableIsSet("WAYPOINT_LIVE_TOKEN_USAGE");
        const bool verifyAuto = verifyUsage || qEnvironmentVariableIsSet("WAYPOINT_LIVE_AUTO");
        if (verifyAuto || qEnvironmentVariableIsSet("WAYPOINT_LIVE_SIGNED_IN_TABS")) {
            qputenv("PATH", savedPath);
            QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
            const auto entrance = QString("http://127.0.0.1:%1/member-catalog").arg(server.serverPort());
            prompt->setProperty("text", QString(
                "Compare the member prices using this browser fixture at %1. Use two workers starting at exactly %1, "
                "one for each named item Alpha and Beta. Follow each item link and report both actual EUR prices "
                "with direct URLs. Include a comparison table with a numeric EUR price and one direct URL per item.").arg(entrance));
            if (verifyAuto)
                QVERIFY(QMetaObject::invokeMethod(sendMessage, "click"));
            else
                QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("delegate"))));
            QElapsedTimer liveTimer;
            liveTimer.start();
            while (companion->property("phase") != "idle" && teamPhase() != "approval" && liveTimer.elapsed() < 45000)
                QTest::qWait(50);
            QVERIFY2(teamPhase() == "approval", qPrintable(companion->property("status").toString()));
            const auto plans = team()->property("assignments").value<QJSValue>().toVariant().toList();
            QCOMPARE(plans.size(), 2);
            for (const auto &plan : plans)
                QCOMPARE(plan.toMap().value("url").toString(), entrance);
            QVERIFY(!siteSignIns->property("checked").toBool());
            QVERIFY(QMetaObject::invokeMethod(siteSignIns, "click"));
            QVERIFY(QMetaObject::invokeMethod(startWorkers, "click"));
            liveTimer.restart();
            while (teamPhase() != "idle" && liveTimer.elapsed() < 95000)
                QTest::qWait(50);
            const auto liveResult = companion->property("resultText").toString();
            const auto liveChat = chatHistory.chat(companion->property("chatId").toString());
            const auto liveTurns = liveChat.value("turns").toList();
            QVERIFY2(!liveTurns.isEmpty(), qPrintable(companion->property("status").toString()));
            const auto liveTable = liveTurns.last().toMap().value("table").toMap();
            const auto liveRows = liveTable.value("rows").toList();
            const auto matchesItem = [&liveRows](const QString &path, const QString &price) {
                return std::any_of(liveRows.cbegin(), liveRows.cend(), [&](const QVariant &entry) {
                    const auto row = entry.toMap();
                    return QUrl(row.value("url").toString()).path() == path
                        && row.value("cells").toStringList().contains(price);
                });
            };
            QVERIFY2(liveRows.size() == 2 && matchesItem("/member-alpha", "73") && matchesItem("/member-beta", "91"),
                     qPrintable(companion->property("status").toString() + " " + liveResult
                                + "\n" + workspace.tableText(liveTable)));
            qInfo("Signed-in Codex compared both authenticated product pages.");
            if (verifyAuto)
                qInfo("The composer selected delegation from the request and waited for plan review.");
            if (verifyUsage) {
                const auto stats = workspace.tokenUsage(7, liveChat.value("id").toString()).value("totals").toMap();
                QVERIFY(stats.value("input").toLongLong() > 0 && stats.value("output").toLongLong() > 0);
                QVERIFY(stats.value("calls").toLongLong() >= 4);
                qInfo("Signed-in Codex reported token usage for the plan, workers and synthesis in the same chat.");
            }
            qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        }
        if (qEnvironmentVariableIsSet("WAYPOINT_LIVE_DELEGATION")) {
            qputenv("PATH", savedPath);
            const auto entrance = QString("http://127.0.0.1:%1/catalog").arg(server.serverPort());
            prompt->setProperty("text", QString("Delegate a comparison using this local test fixture: %1. Both browser workers run on this machine. "
                "Create two assignments, named Alpha and Beta. Assign one item to each. "
                "Both workers must start at exactly %1, follow the corresponding item link, "
                "and report the actual EUR price. Compare the observed prices.").arg(entrance));
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("delegate"))));
            QElapsedTimer liveTimer;
            liveTimer.start();
            while ((companion->property("phase") == "context" || teamPhase() == "planning")
                   && liveTimer.elapsed() < 45000)
                QTest::qWait(50);
            QVERIFY2(teamPhase() == "approval", qPrintable(companion->property("status").toString()));
            QVERIFY(!siteSignIns->property("checked").toBool());
            const auto plans = team()->property("assignments").value<QJSValue>().toVariant().toList();
            QCOMPARE(plans.size(), 2);
            for (const auto &plan : plans)
                QCOMPARE(plan.toMap().value("url").toString(), entrance);
            QVERIFY(QMetaObject::invokeMethod(team(), "acceptPlan"));
            liveTimer.restart();
            while (teamPhase() != "idle" && liveTimer.elapsed() < 95000)
                QTest::qWait(50);
            const auto liveResult = companion->property("resultText").toString();
            QVERIFY2(liveResult.contains("79") && liveResult.contains("99"),
                     qPrintable(companion->property("status").toString() + " " + liveResult));
            qInfo("Signed-in Codex compared both fixture product pages.");
        }
        qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        prompt->setProperty("text", "Queue starter");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE(companion->property("phase").toString(), QString("thinking"));
        const auto queueChat = companion->property("chatId").toString();
        QVERIFY(!queueChat.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(companion, "attachMeeting", Q_ARG(QVariant, QVariant("fixture")),
                                          Q_ARG(QVariant, QVariant("Fixture transcript")),
                                          Q_ARG(QVariant, QVariant("Product evidence selected for this draft."))));
        auto *queueButton = item(companion, "queueFollowup");
        QVERIFY(queueButton);
        prompt->setProperty("text", "Queued first");
        QTRY_VERIFY(queueButton->isVisible() && queueButton->isEnabled());
        clickItem(queueButton);
        prompt->setProperty("text", "Queued second");
        QTRY_VERIFY(queueButton->isEnabled());
        clickItem(queueButton);
        QTRY_COMPARE(chatHistory.chat(queueChat).value("queue").toList().size(), 2);
        QVERIFY(write(dir.filePath("queue-prepared"), {}));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(),
                                  QString("Reply to Queued second"), 12000);
        QCOMPARE(chatHistory.chat(queueChat).value("turns").toList().size(), 6);
        QVERIFY(chatHistory.chat(queueChat).value("queue").toList().isEmpty());

        prompt->setProperty("text", "Interrupted request");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_VERIFY(QFile::exists(dir.filePath("waiting-for-steer")));
        prompt->setProperty("text", "Older follow-up");
        QTRY_VERIFY(queueButton->isVisible() && queueButton->isEnabled());
        clickItem(queueButton);
        prompt->setProperty("text", "Priority follow-up");
        prompt->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        prompt->setProperty("text", "Still typing after sending");
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(),
                                  QString("Reply to Older follow-up"), 12000);
        const auto turns = chatHistory.chat(queueChat).value("turns").toList();
        QCOMPARE(turns.size(), 10);
        QCOMPARE(turns[6].toMap().value("text").toString(), QString("Priority follow-up"));
        QCOMPARE(turns[8].toMap().value("text").toString(), QString("Older follow-up"));
        QCOMPARE(prompt->property("text").toString(), QString("Still typing after sending"));
        QCOMPARE(chatHistory.chat(queueChat).value("draft").toString(), QString("Still typing after sending"));

        QVERIFY(QMetaObject::invokeMethod(window, "toggleSplit"));
        QTRY_VERIFY(window->property("splitVisible").toBool());
        prompt->setProperty("text", "Wait for navigation");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE(companion->property("phase").toString(), QString("thinking"));
        includePage->setProperty("checked", true);
        prompt->setProperty("text", "Check the page I was on");
        QTRY_VERIFY(queueButton->isVisible() && queueButton->isEnabled());
        clickItem(queueButton);
        const auto initialTab = window->property("activeTabId").toInt();
        const auto secondaryTab = window->property("splitTabId").toInt();
        QVERIFY(QMetaObject::invokeMethod(window, "chooseTab", Q_ARG(QVariant, QVariant(secondaryTab))));
        const auto revision = activePage()->property("revision").toInt();
        address->setProperty("text", QString("http://127.0.0.1:%1/alpha").arg(server.serverPort()));
        address->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(activePage() && activePage()->property("revision").toInt() != revision);
        QVERIFY(QMetaObject::invokeMethod(window, "chooseTab", Q_ARG(QVariant, QVariant(initialTab))));
        QVERIFY(write(dir.filePath("page-changed"), {}));
        QTRY_VERIFY(companion->property("status").toString().contains("queued message’s page changed"));
        QTRY_COMPARE(chatHistory.chat(queueChat).value("turns").toList().size(), 12);
        const auto queueBeforeEdit = chatHistory.chat(queueChat).value("queue").toList();
        QCOMPARE(queueBeforeEdit.size(), 1);
        QVERIFY(queueBeforeEdit.first().toMap().value("reviewPage").toBool());
        auto *editFollowup = item(companion, "editFollowup");
        auto *queueViewport = item(companion, "companionBodyScroll");
        QVERIFY(editFollowup && queueViewport);
        // Wait for the queued scroll after the task status and footer resize.
        QTRY_VERIFY(editFollowup->isVisible() && editFollowup->isEnabled()
                    && queueViewport->contains(editFollowup->mapToItem(queueViewport,
                        QPointF(editFollowup->width() / 2, editFollowup->height() / 2))));
        clickItem(editFollowup);
        QTRY_COMPARE(prompt->property("text").toString(), QString("Check the page I was on"));
        QVERIFY(QMetaObject::invokeMethod(window, "toggleSplit"));

        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        address->setProperty("text", QString("http://127.0.0.1:%1/selection").arg(server.serverPort()));
        address->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(activePage() && !activePage()->property("loading").toBool()
                    && activePage()->property("title").toString() == "Selected product note");
        includePage->setProperty("checked", false);
        QVERIFY(QMetaObject::invokeMethod(companion, "attachSelection", Q_ARG(QVariant, window->property("activeTabId"))));
        QTRY_COMPARE(companion->property("sourceMessage").toString(), QString("Selected text attached."));
        prompt->setProperty("text", "Read the selected detail");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("The selection says 25 mm."), 12000);
        if (qEnvironmentVariableIsSet("WAYPOINT_LIVE_SOURCES")) {
            QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
            address->setProperty("text", QString("http://127.0.0.1:%1/alpha").arg(server.serverPort()));
            address->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_VERIFY(activePage() && !activePage()->property("loading").toBool()
                        && activePage()->property("title").toString() == "Alpha");
            QVERIFY(QMetaObject::invokeMethod(companion, "attachPage", Q_ARG(QVariant, window->property("activeTabId"))));
            QTRY_COMPARE(companion->property("sourceMessage").toString(), QString("Page attached."));
            qputenv("PATH", savedPath);
            prompt->setProperty("text", "Use the two supplied sources. Give the selected dimension in digits, "
                                "the Alpha item's price in EUR, and the direct source URL for each.");
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
            QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("idle"), 45000);
            const auto response = companion->property("resultText").toString();
            QVERIFY2(response.contains("25") && response.contains("79")
                     && response.contains("/selection") && response.contains("/alpha"),
                     qPrintable(companion->property("status").toString() + " " + response));
        }
        qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        const auto notesFile = dir.filePath("fit notes.md");
        QVERIFY(write(notesFile, "Bracket clearance: 18 mm."));
        auto *sourcesButton = item(companion, "attachSources");
        QVERIFY(sourcesButton && sourcesButton->isVisible());
        QVERIFY(QMetaObject::invokeMethod(sourcesButton, "click"));
        auto *drop = item(window->contentItem(), "dropDocuments");
        QVERIFY(drop);
        QTRY_VERIFY(drop->isVisible() && drop->width() > 0 && drop->height() > 0);
        const auto dropPoint = drop->mapToScene(QPointF(drop->width() / 2, drop->height() / 2));
        QMimeData document;
        document.setUrls({QUrl::fromLocalFile(notesFile)});
        QDragEnterEvent enter(dropPoint.toPoint(), Qt::MoveAction | Qt::CopyAction, &document, Qt::LeftButton, Qt::ShiftModifier);
        QCoreApplication::sendEvent(window, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent dropped(dropPoint, Qt::MoveAction | Qt::CopyAction, &document, Qt::LeftButton, Qt::ShiftModifier);
        QCoreApplication::sendEvent(window, &dropped);
        QVERIFY(dropped.isAccepted());
        QCOMPARE(dropped.dropAction(), Qt::CopyAction);
        QTRY_COMPARE(companion->property("sourceMessage").toString(), QString("Documents attached."));
        QVERIFY(QFile::exists(notesFile));
        QTest::keyClick(window, Qt::Key_Escape);
        prompt->setProperty("text", "Read the attached fit notes");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("The fit notes specify 18 mm."), 12000);
        if (!QStandardPaths::findExecutable("pdftotext").isEmpty()) {
            QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
            includePage->setProperty("checked", false);
            const auto pdf = dir.filePath("fit sheet.pdf");
            QVERIFY(ReportExport::write(pdf, "Fit sheet", "Radiator mount: 42 mm from the panel.", true));
            filePicker.urls = {QUrl::fromLocalFile(pdf).toString()};
            QVERIFY(QMetaObject::invokeMethod(sourcesButton, "click"));
            auto *choose = item(window->contentItem(), "chooseDocuments");
            QVERIFY(choose);
            QTRY_VERIFY(choose->isVisible() && choose->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(choose, "click"));
            QTRY_COMPARE(companion->property("sourceMessage").toString(), QString("Text excerpts attached."));
            QTest::keyClick(window, Qt::Key_Escape);
            prompt->setProperty("text", "Read the attached fit sheet");
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
            QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("The fit sheet specifies 42 mm."), 12000);
        }
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        const auto pinAddress = QString("http://127.0.0.1:%1/beta?pin=fixture").arg(server.serverPort());
        address->setProperty("text", pinAddress);
        address->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(activePage() && !activePage()->property("loading").toBool()
                    && activePage()->property("url").toUrl() == QUrl(pinAddress));
        const auto pinnedId = window->property("activeTabId");
        const auto pinnedView = activePage();
        auto *tabOptions = item(window->contentItem(), "tabOptions");
        QVERIFY(tabOptions && tabOptions->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(tabOptions, "click"));
        QQuickItem *pinAction = nullptr;
        QTRY_VERIFY((pinAction = item(window->contentItem(), "pinTabMenuAction")) && pinAction->isVisible());
        QVERIFY(QMetaObject::invokeMethod(pinAction, "click"));
        QCOMPARE(window->property("activeTabId"), pinnedId);
        QCOMPARE(activePage(), pinnedView);
        QCOMPARE(workspace.sessionTabs().first().toMap().value("url").toString(), pinAddress);
        QVERIFY(workspace.sessionTabs().first().toMap().value("pinned").toBool());

        QTRY_VERIFY(!pinAction->isVisible());
        const auto countBeforeClose = window->property("tabCount").toInt();
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(window->property("tabCount").toInt(), countBeforeClose - 1);
        QTRY_VERIFY(workspace.sessionTabs().first().toMap().value("url").toString() != pinAddress);
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(activePage() && activePage()->property("url").toUrl() == QUrl(pinAddress));
        QCOMPARE(workspace.sessionTabs().first().toMap().value("url").toString(), pinAddress);
        QVERIFY(workspace.sessionTabs().first().toMap().value("pinned").toBool());
        const auto reopenedPin = window->property("activeTabId");

        const auto openGroupPage = [&](const QString &path) {
            const auto count = window->property("tabCount").toInt();
            QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
            QTRY_COMPARE(window->property("tabCount").toInt(), count + 1);
            const auto url = QString("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(path);
            address->setProperty("text", url);
            address->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_VERIFY(activePage() && !activePage()->property("loading").toBool()
                        && activePage()->property("url").toUrl() == QUrl(url));
        };
        openGroupPage("alpha?group=fixture");
        const auto firstGroupTab = window->property("activeTabId").toInt();
        const auto firstGroupView = activePage();
        QVERIFY(QMetaObject::invokeMethod(tabOptions, "click"));
        QQuickItem *newGroup = nullptr;
        QTRY_VERIFY((newGroup = item(window->contentItem(), "newTabGroup")) && newGroup->isVisible());
        QVERIFY(QMetaObject::invokeMethod(newGroup, "click"));
        auto *editor = window->findChild<QObject *>("tabGroupDialog");
        QVERIFY(editor);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *name = item(window->contentItem(), "tabGroupName");
        QVERIFY(name);
        name->setProperty("text", "Cooling research");
        QVERIFY(QMetaObject::invokeMethod(editor, "accept"));
        QCOMPARE(activePage(), firstGroupView);
        QCOMPARE(window->property("activeTabId").toInt(), firstGroupTab);
        QTRY_VERIFY(!editor->property("visible").toBool());

        openGroupPage("beta?group=fixture");
        const auto secondGroupTab = window->property("activeTabId").toInt();
        const auto secondGroupView = activePage();
        auto *strip = item(window->contentItem(), "tabStrip");
        QVERIFY(strip);
        QQuickItem *badge = nullptr;
        QQuickItem *chip = nullptr;
        const auto center = [](QQuickItem *control) {
            return control->mapToScene(QPointF(control->width() / 2, control->height() / 2));
        };
        QTRY_VERIFY((badge = item(strip, "tabGroup-1")) && badge->isVisible()
                    && strip->contains(strip->mapFromScene(center(badge))));
        QTRY_VERIFY((chip = item(strip, QString("tab-%1").arg(secondGroupTab))) && chip->isVisible()
                    && strip->contains(strip->mapFromScene(center(chip))));
        const auto drag = [&](QQuickItem *source, QQuickItem *destination) {
            const auto from = center(source).toPoint();
            const auto to = center(destination).toPoint();
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
            QTest::mouseMove(window, from + QPoint(to.x() < from.x() ? -28 : 28, 0), 30);
            QTest::mouseMove(window, to, 30);
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
        };
        drag(chip, badge);
        const auto groupedTabs = [&] {
            qsizetype count = 0;
            for (const auto &tab : workspace.sessionTabs())
                if (tab.toMap().value("group").toMap().value("name").toString() == "Cooling research")
                    ++count;
            return count;
        };
        QTRY_COMPARE(groupedTabs(), 2);
        QCOMPARE(activePage(), secondGroupView);
        QCOMPARE(window->property("activeTabId").toInt(), secondGroupTab);
        QVERIFY(QMetaObject::invokeMethod(badge, "click"));
        QTRY_VERIFY(!chip->isVisible());
        QCOMPARE(activePage(), secondGroupView);
        QVERIFY(QMetaObject::invokeMethod(badge, "click"));
        QTRY_VERIFY(chip->isVisible());
        openGroupPage("start?outside=fixture");
        const auto outsideId = window->property("activeTabId").toInt();
        QQuickItem *outside = nullptr;
        QTRY_VERIFY((outside = item(strip, QString("tab-%1").arg(outsideId))) && outside->isVisible()
                    && strip->contains(strip->mapFromScene(center(outside))));
        QTRY_VERIFY((chip = item(strip, QString("tab-%1").arg(secondGroupTab))) && chip->isVisible()
                    && strip->contains(strip->mapFromScene(center(chip))));
        drag(chip, outside);
        QTRY_COMPARE(groupedTabs(), 1);
        QVERIFY(QMetaObject::invokeMethod(window, "chooseTab", Q_ARG(QVariant, QVariant(secondGroupTab))));
        QCOMPARE(activePage(), secondGroupView);

        QVERIFY(QMetaObject::invokeMethod(window, "chooseTab", Q_ARG(QVariant, QVariant(firstGroupTab))));
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(groupedTabs(), 0);
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(groupedTabs(), 1);
        QTRY_VERIFY((badge = item(strip, "tabGroup-1")) && badge->isVisible());
        QVERIFY(QMetaObject::invokeMethod(badge, "click"));
        const auto groupIsCollapsed = [&] {
            for (const auto &tab : workspace.sessionTabs()) {
                const auto group = tab.toMap().value("group").toMap();
                if (group.value("id").toInt() == 1)
                    return group.value("collapsed").toBool();
            }
            return false;
        };
        QTRY_VERIFY(groupIsCollapsed());

        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        QVERIFY(QMetaObject::invokeMethod(window, "chooseTab", Q_ARG(QVariant, QVariant(secondGroupTab))));
        auto *chatWorkspace = item(window->contentItem(), "chatWorkspace");
        auto *chatStrip = item(window->contentItem(), "chatPageStrip");
        QVERIFY(chatWorkspace && chatStrip);
        QVERIFY(QMetaObject::invokeMethod(chatWorkspace, "click"));
        QTRY_COMPARE(window->property("chatLayout").toString(), QString("full"));
        QTRY_VERIFY(chatStrip->isVisible() && chatStrip->width() > 0 && chatStrip->height() > 0
                    && center(chatStrip).y() > center(strip).y());
        QVERIFY(!activePage());
        QTRY_VERIFY((chip = item(strip, QString("tab-%1").arg(secondGroupTab))) && chip->isVisible()
                    && strip->contains(strip->mapFromScene(center(chip))));
        drag(chip, chatStrip);
        QTRY_COMPARE(window->property("chatLayout").toString(), QString("pages"));
        QCOMPARE(activePage(), secondGroupView);
        const auto pageChat = companion->property("chatId").toString();
        QVERIFY(!pageChat.isEmpty());
        QCOMPARE(window->property("activeOwner").toString(), pageChat);
        QQuickItem *chatChip = nullptr;
        QTRY_VERIFY((chatChip = item(chatStrip, QString("tab-%1").arg(secondGroupTab))) && chatChip->isVisible());
        QVERIFY(!chip->isVisible());
        const auto pageContextCount = [&]() {
            QVariant context;
            if (!QMetaObject::invokeMethod(window, "visiblePageContext", Q_RETURN_ARG(QVariant, context)))
                return -1;
            return int(context.value<QJSValue>().toVariant().toList().size());
        };
        QCOMPARE(pageContextCount(), 1);
        QTest::keyClick(window, Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(window->property("chatLayout").toString(), QString("wide"));
        QTRY_VERIFY(!companion->isVisible());
        QTest::keyClick(window, Qt::Key_E, Qt::ControlModifier);
        QTRY_COMPARE(window->property("chatLayout").toString(), QString("full"));
        QCOMPARE(pageContextCount(), 0);
        QVERIFY(includePage->property("checked").toBool());
        prompt->setProperty("text", "Answer without visible pages");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("Visible pages excluded."), 12000);
        QTest::keyClick(window, Qt::Key_E, Qt::ControlModifier);
        QTRY_COMPARE(window->property("chatLayout").toString(), QString("pages"));
        QCOMPARE(activePage(), secondGroupView);
        prompt->setProperty("text", "Open a second chat page");
        QVERIFY(QMetaObject::invokeMethod(sendMessage, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("approval"), 12000);
        QVERIFY(QMetaObject::invokeMethod(companion, "approve"));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("idle"), 12000);
        QCOMPARE(companion->property("resultText").toString(), QString("Opened a chat page."));
        QCOMPARE(window->property("activeOwner").toString(), pageChat);
        QVERIFY(activePage() && activePage() != secondGroupView);
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(pageContextCount(), 2);
        if (qEnvironmentVariableIsSet("WAYPOINT_LIVE_CHAT_PAGES")) {
            qputenv("PATH", savedPath);
            prompt->setProperty("text", "What price and size does the Beta fixture page list? "
                                "What phrase is on the other visible page? Cite both URLs.");
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
            QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("idle"), 45000);
            const auto response = companion->property("resultText").toString();
            QVERIFY2(response.contains("99") && response.contains("360")
                     && response.contains("Workflow start", Qt::CaseInsensitive)
                     && response.contains("/beta") && response.contains("/start"),
                     qPrintable(companion->property("status").toString() + " " + response));
            qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        }
        QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(activePage(), secondGroupView);

        QTRY_VERIFY((chatChip = item(chatStrip, QString("tab-%1").arg(secondGroupTab))) && chatChip->isVisible());
        drag(chatChip, strip);
        QTRY_COMPARE(window->property("chatLayout").toString(), QString("side"));
        QCOMPARE(activePage(), secondGroupView);
        QCOMPARE(window->property("activeOwner").toString(), QString());
        QVERIFY(QMetaObject::invokeMethod(tabOptions, "click"));
        QQuickItem *moveToChat = nullptr;
        QTRY_VERIFY((moveToChat = item(window->contentItem(), "moveTabToChat")) && moveToChat->isVisible());
        QVERIFY(QMetaObject::invokeMethod(moveToChat, "click"));
        QTRY_COMPARE(window->property("activeOwner").toString(), pageChat);
        const auto ownedPage = secondGroupView->property("url").toUrl();
        const auto session = workspace.sessionTabs();
        QVERIFY(std::any_of(session.begin(), session.end(), [&](const QVariant &entry) {
            const auto tab = entry.toMap();
            return tab.value("url").toUrl() == ownedPage && tab.value("ownerChat").toString() == pageChat;
        }));
        QVERIFY(QMetaObject::invokeMethod(window, "resumeChat", Q_ARG(QVariant, QVariant(queueChat))));
        QTRY_VERIFY(!chatStrip->isVisible() || !item(chatStrip, QString("tab-%1").arg(secondGroupTab))
                    || !item(chatStrip, QString("tab-%1").arg(secondGroupTab))->isVisible());
        QCOMPARE(pageContextCount(), 0);

        // The download store resolves aliases such as macOS /var -> /private/var.
        const QDir downloadRoot(QDir(dir.path()).canonicalPath());
        const auto downloadDirectory = downloadRoot.filePath("local downloads");
        const auto alternateDirectory = downloadRoot.filePath("save as");
        QVERIFY(QDir().mkpath(downloadDirectory));
        QVERIFY(QDir().mkpath(alternateDirectory));
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        const auto enterAddress = [&](const QString &addressText) {
            QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
            address->forceActiveFocus();
            QTRY_VERIFY(address->hasActiveFocus());
            address->setProperty("text", addressText);
            QTest::keyClick(window, Qt::Key_Return);
        };
        enterAddress("waypoint://settings/downloads");
        auto *downloads = item(window->contentItem(), "downloadsPane");
        QVERIFY(downloads);
        QTRY_VERIFY(downloads->isVisible() && downloads->property("settingsMode").toBool());
        auto *chooseFolder = item(downloads, "chooseDownloadFolder");
        QVERIFY(chooseFolder);
        QVERIFY(QMetaObject::invokeMethod(chooseFolder, "click"));
        QTRY_COMPARE(downloadPicker.requested, QString("folder"));
        const auto folderUrl = QUrl::fromLocalFile(downloadDirectory);
        downloadPicker.select(folderUrl);
        QTRY_COMPARE(workspace.downloadFolder(), folderUrl);

        const auto attachmentAddress = QString("http://127.0.0.1:%1/download?fixture=").arg(server.serverPort());
        QVERIFY(workspace.askDownloadLocation());
        enterAddress(attachmentAddress + "declined");
        QTRY_COMPARE(downloadPicker.requested, QString("file"));
        downloadPicker.dismiss();
        QVERIFY(workspace.downloadHistory().isEmpty());
        QVERIFY(!QFile::exists(downloadDirectory + "/fixture.txt"));

        enterAddress(attachmentAddress + "chosen");
        QTRY_COMPARE(downloadPicker.requested, QString("file"));
        QCOMPARE(downloadPicker.suggestion, QUrl::fromLocalFile(downloadDirectory + "/fixture.txt"));
        QCOMPARE(downloadPicker.startingDirectory, folderUrl);
        const auto chosenFile = alternateDirectory + "/renamed.txt";
        downloadPicker.select(QUrl::fromLocalFile(chosenFile));
        QTRY_COMPARE(workspace.downloadHistory().size(), 1);
        QCOMPARE(workspace.downloadHistory().first().toMap().value("state").toString(), QString("completed"));
        const auto chosenEntry = workspace.downloadHistory().first().toMap().value("id").toString();
        QFile savedFile(chosenFile);
        QVERIFY(savedFile.open(QIODevice::ReadOnly));
        QCOMPARE(savedFile.readAll(), QByteArray("Fixture download content"));
        savedFile.close();

        enterAddress("waypoint://settings/downloads");
        auto *askDownload = item(downloads, "askDownloadLocation");
        QTRY_VERIFY(askDownload && askDownload->isVisible());
        QVERIFY(QMetaObject::invokeMethod(askDownload, "click"));
        QVERIFY(!workspace.askDownloadLocation());
        enterAddress(attachmentAddress + "first");
        QTRY_COMPARE(workspace.downloadHistory().size(), 2);
        enterAddress(attachmentAddress + "repeat");
        QTRY_COMPARE(workspace.downloadHistory().size(), 3);
        QVERIFY(downloadPicker.requested.isEmpty());
        QVERIFY(QFile::exists(downloadDirectory + "/fixture.txt"));
        QVERIFY(QFile::exists(downloadDirectory + "/fixture (1).txt"));
        QTest::keyClick(window, Qt::Key_Y, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(downloads->isVisible() && !downloads->property("settingsMode").toBool());
        QTRY_VERIFY(item(downloads, "downloadHistoryEntry"));
        enterAddress(attachmentAddress + "slow");
        QTest::keyClick(window, Qt::Key_Y, Qt::ControlModifier | Qt::ShiftModifier);
        QQuickItem *cancelDownload = nullptr;
        QTRY_VERIFY((cancelDownload = item(downloads, "cancelActiveDownload")) && cancelDownload->isVisible());
        auto *pauseDownload = item(downloads, "pauseActiveDownload");
        QVERIFY(pauseDownload);
        QCOMPARE(pauseDownload->property("text").toString(), QString("Pause"));
        QVERIFY(QMetaObject::invokeMethod(pauseDownload, "click"));
        QTRY_COMPARE(pauseDownload->property("text").toString(), QString("Resume"));
        QVERIFY(QMetaObject::invokeMethod(pauseDownload, "click"));
        QTRY_COMPARE(pauseDownload->property("text").toString(), QString("Pause"));
        QVERIFY(QMetaObject::invokeMethod(cancelDownload, "click"));
        QTRY_COMPARE(workspace.downloadHistory().size(), 4);
        QCOMPARE(workspace.downloadHistory().first().toMap().value("state").toString(), QString("cancelled"));
        QVERIFY(!QFile::exists(downloadDirectory + "/fixture (2).txt"));

        QVERIFY(QMetaObject::invokeMethod(window, "openMeetings"));
        auto *meetingPane = item(window->contentItem(), "meetingsPane");
        QVERIFY(meetingPane);
        QTRY_VERIFY(meetingPane->isVisible());
        auto *recordButton = item(meetingPane, "recordMeeting");
        QVERIFY(recordButton);
        QVERIFY(recordButton->isVisible() && recordButton->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        const auto catalog = QString("http://127.0.0.1:%1/catalog").arg(server.serverPort());
        prompt->setProperty("text", "Recover the catalog comparison at " + catalog);
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("delegate"))));
        QTRY_COMPARE_WITH_TIMEOUT(teamPhase(), QString("approval"), 12000);
        QTRY_COMPARE(workspace.savedDelegations().size(), 1);
        const auto recoveryId = workspace.savedDelegations().first().toMap().value("planId").toString();
        const auto recoveryChat = workspace.savedDelegations().first().toMap().value("chatId").toString();
        QVERIFY(!recoveryId.isEmpty() && !recoveryChat.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(siteSignIns, "click"));
        QVERIFY(siteSignIns->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(startWorkers, "click"));
        const auto checkpoint = [&]() {
            return workspace.savedDelegations().first().toMap().value("assignments").toList();
        };
        QTRY_VERIFY(checkpoint().at(0).toMap().value("checkpoint").toMap().value("complete").toBool());
        QTRY_COMPARE(checkpoint().at(1).toMap().value("checkpoint").toMap().value("interaction").toMap()
                     .value("kind").toString(), QString("ask_user"));
        const auto pendingWorker = checkpoint().at(1).toMap().value("checkpoint").toMap();
        QVERIFY(!pendingWorker.value("complete").toBool());
        QVERIFY(pendingWorker.value("nextPage").toString().endsWith("/beta"));
        const auto manager = item(window->contentItem(), "delegatedRuns");
        const auto appTasksButton = item(window->contentItem(), "taskHistoryButton");
        const auto newThread = item(companion, "newCompanionChat");
        QVERIFY(manager && appTasksButton && newThread && newThread->isEnabled());
        const auto tabCountWithRecovery = window->property("tabCount").toInt();
        QVERIFY(QMetaObject::invokeMethod(newThread, "click"));
        prompt->setProperty("text", "Compare independent fixture at " + catalog);
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("delegate"))));
        QTRY_COMPARE_WITH_TIMEOUT(teamPhase(), QString("approval"), 12000);
        const auto independentChat = companion->property("chatId").toString();
        QVERIFY(!independentChat.isEmpty() && independentChat != recoveryChat);
        QVERIFY(!siteSignIns->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(startWorkers, "click"));
        QTRY_COMPARE(team()->property("requests").value<QJSValue>().toVariant().toList().size(), 2);
        QCOMPARE(window->property("tabCount").toInt(), tabCountWithRecovery + 2);
        const auto activeRunCount = [&]() { return manager->property("rows").value<QJSValue>().toVariant().toList().size(); };
        QCOMPARE(activeRunCount(), 2);
        QCOMPARE(appTasksButton->property("text").toString(), QString("Tasks (2)"));

        const auto selectRun = [&](const QString &query) {
            QVERIFY(QMetaObject::invokeMethod(appTasksButton, "click"));
            libraryFilter->setProperty("text", query);
            QQuickItem *row = nullptr;
            QTRY_VERIFY((row = item(reportList, "activeTaskRow")) && row->isVisible());
            QVERIFY(QMetaObject::invokeMethod(row, "click"));
        };
        selectRun("Recover the catalog comparison");
        auto *openRun = item(window->contentItem(), "reviewPlanFromHistory");
        QVERIFY(openRun && openRun->isVisible() && openRun->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(openRun, "click"));
        QTRY_COMPARE(companion->property("chatId").toString(), recoveryChat);
        QCOMPARE(teamPhase(), QString("working"));
        selectRun("Recover the catalog comparison");
        auto *pauseRun = item(window->contentItem(), "pauseRunFromHistory");
        QVERIFY(pauseRun && pauseRun->isVisible());
        QVERIFY(QMetaObject::invokeMethod(pauseRun, "click"));
        QTRY_COMPARE(companion->property("phase").toString(), QString("idle"));
        QCOMPARE(activeRunCount(), 1);
        selectRun("Compare independent fixture");
        auto *taskRequests = item(window->contentItem(), "taskWorkerRequests");
        QVERIFY(taskRequests);
        auto *taskMessage = item(taskRequests, "workerRequestMessage");
        auto *taskReply = item(taskRequests, "workerRequestReply");
        auto *taskSend = item(taskRequests, "answerWorkerRequest");
        auto *openWorker = item(taskRequests, "openWorkerRequestTab");
        QVERIFY(taskMessage && taskReply && taskSend && openWorker);
        QTRY_VERIFY(taskRequests->isVisible());
        QCOMPARE(taskMessage->property("text").toString(), QString("Which bracket should I check?"));
        QVERIFY(!taskSend->isEnabled());
        taskReply->setProperty("text", "AM5");
        QVERIFY(QMetaObject::invokeMethod(taskSend, "click"));
        QTRY_COMPARE(taskSend->property("text").toString(), QString("Continue worker"));
        QVERIFY(QMetaObject::invokeMethod(openWorker, "click"));
        QTRY_VERIFY(activePage() && activePage()->property("url").toUrl().path() == "/catalog");
        enterAddress(QString("http://127.0.0.1:%1/beta").arg(server.serverPort()));
        QTRY_VERIFY(activePage() && activePage()->property("url").toUrl().path() == "/beta"
                    && activePage()->property("title").toString() == "Beta"
                    && !activePage()->property("loading").toBool());
        selectRun("Compare independent fixture");
        QTRY_VERIFY(taskSend->isVisible() && taskSend->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(taskSend, "click"));
        const auto otherAnswer = [&]() {
            const auto turns = chatHistory.chat(independentChat).value("turns").toList();
            return turns.isEmpty() ? QString() : turns.last().toMap().value("text").toString();
        };
        QTRY_COMPARE_WITH_TIMEOUT(otherAnswer(), QString("Both independent findings are ready."), 12000);
        QCOMPARE(companion->property("chatId").toString(), recoveryChat);
        QVERIFY(companion->property("resultText").toString().isEmpty());
        QCOMPARE(activeRunCount(), 0);
        QCOMPARE(workspace.savedDelegations().first().toMap().value("planId").toString(), recoveryId);

        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        window->setProperty("libraryVisible", false);
        prompt->setProperty("text", QString("Check catalog filters at http://127.0.0.1:%1").arg(server.serverPort()));
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("delegate"))));
        QTRY_COMPARE_WITH_TIMEOUT(teamPhase(), QString("approval"), 12000);
        const auto editablePlans = [&]() { return workspace.savedDelegations().first().toMap().value("assignments").toList(); };
        const int tabsBeforeReview = window->property("tabCount").toInt();
        auto *editPlan = item(companion, "editDelegatedPlan");
        QVERIFY(editPlan && editPlan->isVisible());
        QVERIFY(QMetaObject::invokeMethod(editPlan, "click"));
        QQuickItem *savePlan = nullptr;
        QTRY_VERIFY((savePlan = item(window->contentItem(), "savePlanRevision")) && savePlan->isVisible());
        auto *editedUrl = item(window->contentItem(), "planWorkerAddress-0");
        auto *editedObjective = item(window->contentItem(), "planWorkerObjective-0");
        auto *editedOverview = item(window->contentItem(), "planOverview");
        auto *addWorker = item(window->contentItem(), "addPlanWorker");
        QVERIFY(editedUrl && editedObjective && editedOverview && addWorker);
        QVERIFY(QMetaObject::invokeMethod(addWorker, "click"));
        QQuickItem *removeWorker = nullptr;
        QTRY_VERIFY((removeWorker = item(window->contentItem(), "removePlanWorker-2")) && removeWorker->isVisible());
        QVERIFY(QMetaObject::invokeMethod(removeWorker, "click"));
        const auto draftUrl = editedUrl->property("text").toString();
        editedUrl->setProperty("text", "file:///tmp/not-an-approved-website");
        QVERIFY(QMetaObject::invokeMethod(savePlan, "click"));
        QVERIFY(savePlan->isVisible());
        QCOMPARE(editablePlans().first().toMap().value("url").toString(), draftUrl);
        editedUrl->setProperty("text", draftUrl + "?review=1");
        editedObjective->setProperty("text", "Filter test Reviewed Filter");
        editedOverview->setProperty("text", "Review the product catalog.");
        auto *reviewSignIns = item(companion, "useWorkerSiteSignIns");
        QVERIFY(reviewSignIns);
        QVERIFY(QMetaObject::invokeMethod(savePlan, "click"));
        QTRY_VERIFY(!savePlan->isVisible());
        QCOMPARE(editablePlans().first().toMap().value("url").toString(), draftUrl + "?review=1");
        QCOMPARE(editablePlans().first().toMap().value("objective").toString(), QString("Filter test Reviewed Filter"));
        QVERIFY(QMetaObject::invokeMethod(reviewSignIns, "click"));
        QVERIFY(reviewSignIns->property("checked").toBool());
        auto *revisePlan = item(companion, "requestDelegatedPlanRevision");
        QVERIFY(revisePlan && revisePlan->isVisible());
        QVERIFY(QMetaObject::invokeMethod(revisePlan, "click"));
        QTRY_VERIFY(savePlan->isVisible());
        auto *revisionField = item(window->contentItem(), "planRevision");
        QVERIFY(revisionField && revisionField->isVisible());
        revisionField->setProperty("text", "Use a separate alternate-price check");
        QVERIFY(QMetaObject::invokeMethod(savePlan, "click"));
        QTRY_COMPARE(teamPhase(), QString("approval"));
        QCOMPARE(editablePlans().last().toMap().value("name").toString(), QString("Alternate price"));
        QVERIFY(!reviewSignIns->property("checked").toBool());
        QCOMPARE(window->property("tabCount").toInt(), tabsBeforeReview);
        openBrowserPermissions();
        setPermission("type", 1);
        applyPermissions();
        QCOMPARE(workspace.browserPermissions().value("type").toString(), QString("ask"));
        QVERIFY(startWorkers->isVisible() && QMetaObject::invokeMethod(startWorkers, "click"));
        auto *controlRequests = item(companion, "chatWorkerRequests");
        QVERIFY(controlRequests);
        auto *controlSelector = item(controlRequests, "workerRequestSelector");
        auto *controlMessage = item(controlRequests, "workerRequestMessage");
        auto *approveControl = item(controlRequests, "answerWorkerRequest");
        auto *declineControl = item(controlRequests, "declineWorkerControl");
        QVERIFY(controlSelector && controlMessage && approveControl && declineControl);
        QTRY_COMPARE(controlSelector->property("count").toInt(), 2);
        auto *controlWorkerTab = item(controlRequests, "openWorkerRequestTab");
        QVERIFY(controlWorkerTab && QMetaObject::invokeMethod(controlWorkerTab, "click"));
        QTRY_VERIFY(activePage() && activePage()->property("url").toUrl().query() == "review=1");
        controlSelector->setProperty("currentIndex", 1);
        QVERIFY(QMetaObject::invokeMethod(controlSelector, "activated", Q_ARG(int, 1)));
        QTRY_COMPARE(controlMessage->property("text").toString(), QString("Click “Hide the price”"));
        QVERIFY(declineControl->isVisible());
        QVERIFY(QMetaObject::invokeMethod(declineControl, "click"));
        for (const QString &step : {QString("Choose “240 mm” in “Radiator size”"),
                                    QString("Click “Show matching coolers”")}) {
            QTRY_COMPARE(controlMessage->property("text").toString(), step);
            QVERIFY(approveControl->isVisible() && approveControl->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(approveControl, "click"));
        }
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(),
                                  QString("Both filtered catalog findings verified."), 12000);
        QCOMPARE(activeRunCount(), 0);
        QCOMPARE(workspace.savedDelegations().size(), 1);
        const auto controlHistory = workspace.runs().first().toMap().value("body").toString();
        QVERIFY(controlHistory.contains("Enter text in “Catalog query” · Applied automatically"));
        QVERIFY(controlHistory.contains("Click “Hide the price” · Declined"));
        QVERIFY(!controlHistory.contains("arctic"));
        const bool verifyPlanRevision = qEnvironmentVariableIsSet("WAYPOINT_LIVE_PLAN_REVISION");
        const bool verifyAutonomy = qEnvironmentVariableIsSet("WAYPOINT_LIVE_AUTONOMY");
        if (verifyPlanRevision || verifyAutonomy || qEnvironmentVariableIsSet("WAYPOINT_LIVE_WORKER_CONTROLS")) {
            qputenv("PATH", savedPath);
            QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
            const auto base = QString("http://127.0.0.1:%1").arg(server.serverPort());
            prompt->setProperty("text", QString(
                "Compare prices in this local catalog fixture. Assign one worker to start at %1/worker-filter. "
                "That worker must type arctic in Catalog query, choose 240 mm in Radiator size, then click Show matching "
                "coolers and report the price displayed. Assign a second worker to start at %1/worker-extras and read "
                "the alternate price without changing the page. Return both observed prices with direct URLs.").arg(base));
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("delegate"))));
            QTRY_COMPARE_WITH_TIMEOUT(teamPhase(), QString("approval"), 45000);
            if (verifyPlanRevision) {
                const int tabsBeforeRevision = window->property("tabCount").toInt();
                QVERIFY(QMetaObject::invokeMethod(revisePlan, "click"));
                QTRY_VERIFY(revisionField->isVisible());
                revisionField->setProperty("text", "Rename only the worker starting at /worker-extras to Alternate listing. "
                                                   "Keep both exact starting URLs and both objectives as written.");
                QVERIFY(QMetaObject::invokeMethod(savePlan, "click"));
                QTRY_COMPARE_WITH_TIMEOUT(teamPhase(), QString("approval"), 45000);
                const auto revised = editablePlans();
                const auto renamed = std::find_if(revised.cbegin(), revised.cend(), [](const QVariant &entry) {
                    return QUrl(entry.toMap().value("url").toString()).path() == "/worker-extras";
                });
                QVERIFY(renamed != revised.cend());
                QCOMPARE(renamed->toMap().value("name").toString(), QString("Alternate listing"));
                QCOMPARE(window->property("tabCount").toInt(), tabsBeforeRevision);
                qInfo("Signed-in Codex revised the plan while the workers waited for review.");
            }
            if (verifyAutonomy) {
                openBrowserPermissions();
                setPermission("type", 1);
                setPermission("select", 1);
                applyPermissions();
            }
            QVERIFY(QMetaObject::invokeMethod(startWorkers, "click"));
            const auto workerStatus = [&]() {
                QStringList lines{companion->property("status").toString(), companion->property("resultText").toString()};
                if (team()) {
                    const auto workers = team()->property("progress").value<QJSValue>().toVariant().toList();
                    for (const auto &worker : workers)
                        lines << worker.toMap().value("status").toString();
                } else {
                    lines << workspace.runs().value(0).toMap().value("body").toString();
                }
                return lines.join('\n');
            };
            QStringList expectedReviews;
            if (!verifyAutonomy)
                expectedReviews << "Type “arctic” into “Catalog query”" << "Choose “240 mm” in “Radiator size”";
            expectedReviews << "Click “Show matching coolers”";
            for (const QString &step : expectedReviews) {
                QElapsedTimer settle;
                settle.start();
                while (controlMessage->property("text").toString().isEmpty() && teamPhase() == "working"
                       && settle.elapsed() < 130000)
                    QTest::qWait(50);
                const auto proposal = controlMessage->property("text").toString();
                QVERIFY2(proposal == step, qPrintable(QString("Expected %1, received %2\n").arg(step, proposal)
                    + workerStatus()));
                QVERIFY(approveControl->isVisible() && approveControl->isEnabled());
                QVERIFY(QMetaObject::invokeMethod(approveControl, "click"));
            }
            QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("idle"), 90000);
            const auto answer = companion->property("resultText").toString();
            QVERIFY2(answer.contains("119") && answer.contains("129"),
                     qPrintable(companion->property("status").toString() + " " + answer));
            qInfo("Signed-in Codex used the approved search field, filter and button in a worker tab.");
            if (verifyAutonomy) {
                const auto trace = workspace.runs().first().toMap().value("body").toString();
                QVERIFY(trace.contains("Enter text in “Catalog query” · Applied automatically"));
                QVERIFY(trace.contains("Choose “240 mm” in “Radiator size” · Applied automatically"));
                qInfo("The worker applied the allowed search and filter controls and waited for the click approval.");
            }
            qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        }

        const auto notedChat = chatHistory.appendExchange({}, "What is the maximum radiator length?",
                                                          "Maximum radiator length is 280 mm.");
        QVERIFY(!notedChat.isEmpty() && chatHistory.rename(notedChat, "Prior Cooling Decision"));
        const auto otherNote = chatHistory.appendExchange({}, "Use mention Prior Cooling Decision", "No measurements in this chat.");
        QVERIFY(!otherNote.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        enterAddress(QString("http://127.0.0.1:%1/alpha").arg(server.serverPort()));
        QTRY_VERIFY(activePage() && activePage()->property("title").toString() == "Alpha");
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
        enterAddress(QString("http://127.0.0.1:%1/beta").arg(server.serverPort()));
        QTRY_VERIFY(activePage() && activePage()->property("title").toString() == "Beta");
        const auto betaTab = window->property("activeTabId");
        auto *mentionPicker = item(companion, "mentionPicker");
        QVERIFY(mentionPicker);
        const auto writeMention = [&](const QString &text) {
            prompt->setProperty("text", text);
            prompt->setProperty("cursorPosition", text.size());
            prompt->forceActiveFocus();
        };
        writeMention("Address sample@example.com");
        QVERIFY(!mentionPicker->isVisible());
        writeMention("Use mention @Alp");
        QTRY_VERIFY(mentionPicker->isVisible() && mentionPicker->property("count").toInt() >= 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!mentionPicker->isVisible());
        writeMention("Use mention @Alph");
        QTRY_VERIFY(mentionPicker->isVisible());
        const auto firstMention = [&]() {
            return mentionPicker->property("choices").value<QJSValue>().toVariant().toList().value(0).toMap();
        };
        QCOMPARE(firstMention().value("title").toString(), QString("Alpha"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(prompt->property("text").toString(), QString("Use mention Alpha"));
        QCOMPARE(window->property("activeTabId"), betaTab);
        includePage->setProperty("checked", false);
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("Read the mentioned Alpha tab."), 12000);
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        writeMention("Use mention @Prior");
        QTRY_VERIFY(mentionPicker->isVisible());
        QCOMPARE(firstMention().value("id").toString(), notedChat);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(prompt->property("text").toString(), QString("Use mention Prior Cooling Decision"));
        includePage->setProperty("checked", false);
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(), QString("Read the mentioned chat."), 12000);
        if (qEnvironmentVariableIsSet("WAYPOINT_LIVE_MENTIONS")) {
            QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
            writeMention("Give the exact price from @Alph");
            QTRY_VERIFY(mentionPicker->isVisible());
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_COMPARE(prompt->property("text").toString(), QString("Give the exact price from Alpha"));
            writeMention(prompt->property("text").toString() + " and the maximum radiator length from @Prior");
            QTRY_VERIFY(mentionPicker->isVisible());
            QCOMPARE(firstMention().value("id").toString(), notedChat);
            QTest::keyClick(window, Qt::Key_Return);
            QTRY_COMPARE(prompt->property("text").toString(),
                         QString("Give the exact price from Alpha and the maximum radiator length from Prior Cooling Decision"));
            includePage->setProperty("checked", false);
            qputenv("PATH", savedPath);
            QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
            QTRY_COMPARE_WITH_TIMEOUT(companion->property("phase").toString(), QString("idle"), 45000);
            const auto response = companion->property("resultText").toString();
            QVERIFY2(response.contains("79") && response.contains("280"),
                     qPrintable(companion->property("status").toString() + " " + response));
            QCOMPARE(window->property("activeTabId"), betaTab);
            qInfo("Signed-in Codex answered from a mentioned tab and saved chat without switching pages.");
            qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        }

        workspace.saveCompanion("Build adviser", "Check product specifications.");
        workspace.saveCompanion("Writing", "Draft short paragraphs.");
        QVERIFY(workspace.saveMemory("Writing", "Writing-only fact"));
        workspace.selectCompanion("Build adviser");
        if (!window->property("companionVisible").toBool())
            QVERIFY(QMetaObject::invokeMethod(window, "toggleCompanion"));
        QVERIFY(QMetaObject::invokeMethod(companion, "startNewChat"));
        QVERIFY(QMetaObject::invokeMethod(window, "navigate", Q_ARG(QVariant, QVariant("waypoint://settings/memory"))));
        auto *memoryPane = item(window->contentItem(), "memoryPane");
        QVERIFY(memoryPane && memoryPane->isVisible());
        auto *memoryScope = item(memoryPane, "memoryScope");
        auto *memoryText = item(memoryPane, "memoryText");
        auto *saveMemory = item(memoryPane, "saveMemory");
        QVERIFY(memoryScope && memoryText && saveMemory);
        memoryText->setProperty("text", "Ship to Finland.");
        QVERIFY(QMetaObject::invokeMethod(saveMemory, "click"));
        QCOMPARE(workspace.memory(), QString("Ship to Finland."));
        memoryScope->setProperty("currentIndex", 2);
        QCOMPARE(memoryScope->property("currentValue").toString(), QString("Build adviser"));
        QVERIFY(QMetaObject::invokeMethod(memoryScope, "activated", Q_ARG(int, 2)));
        memoryText->setProperty("text", "Socket AM5.");
        QVERIFY(QMetaObject::invokeMethod(saveMemory, "click"));
        QCOMPARE(workspace.memory("Build adviser"), QString("Socket AM5."));
        auto *memoryToggle = item(companion, "includeSavedMemory");
        QTRY_VERIFY(memoryToggle && memoryToggle->isVisible() && memoryToggle->property("checked").toBool());
        QVERIFY(meetings.addTask("Pack the prototype"));
        QVERIFY(QMetaObject::invokeMethod(companion, "attachWorkspaceContext",
                                          Q_ARG(QVariant, QVariant(workspaceContext.preview()))));
        QVERIFY(!memoryToggle->isVisible());
        prompt->setProperty("text", "Read only the reviewed tasks");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(),
                                  QString("Only the reviewed tasks arrived."), 12000);
        QVERIFY(memoryToggle->isVisible() && memoryToggle->property("checked").toBool());
        prompt->setProperty("text", "Check scoped memory");
        QVERIFY(QMetaObject::invokeMethod(companion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(companion->property("resultText").toString(),
                                  QString("Use AM5 and compare delivery to Finland."), 12000);
        auto *companionMenuButton = item(companion, "companionMenuButton");
        QVERIFY(companionMenuButton);
        QVERIFY(QMetaObject::invokeMethod(companionMenuButton, "click"));
        QQuickItem *saveAsSkill = nullptr;
        QTRY_VERIFY((saveAsSkill = item(window->contentItem(), "saveChatAsSkill")) && saveAsSkill->isVisible());
        QVERIFY(QMetaObject::invokeMethod(saveAsSkill, "click"));
        QQuickItem *skillName = nullptr;
        QTRY_VERIFY((skillName = item(window->contentItem(), "skillTitle")) && skillName->isVisible());
        auto *skillInstructions = item(window->contentItem(), "skillInstructions");
        auto *saveSkill = item(window->contentItem(), "saveSkill");
        QVERIFY(skillInstructions && saveSkill);
        QCOMPARE(skillInstructions->property("text").toString(), QString("Check scoped memory"));
        skillName->setProperty("text", "Fit checklist");
        skillInstructions->setProperty("text", "Run my fit checklist");
        QVERIFY(QMetaObject::invokeMethod(saveSkill, "click"));
        QTRY_COMPARE(workspace.workflows().size(), 1);
        QCOMPARE(workspace.workflows().first().toMap().value("scope").toString(), QString("Build adviser"));

        auto restartQueue = queueBeforeEdit;
        restartQueue.append(QVariantMap{
            {"text", "Run the recovered document request"}, {"mode", "auto"},
            {"sources", QVariantList{QVariantMap{{"name", "Fit note"}, {"page", ""},
                                                  {"text", "Recorded clearance is 42 mm."}}}}
        });
        QCOMPARE(chatHistory.saveQueue(queueChat, restartQueue, {}), queueChat);
        // Leave an ordinary page selected with the pinned page alongside it.
        QVERIFY(QMetaObject::invokeMethod(window, "chooseTab", Q_ARG(QVariant, QVariant(outsideId))));
        QVERIFY(window->setProperty("splitTabId", reopenedPin));
        QVERIFY(window->property("splitVisible").toBool());
        QTRY_VERIFY(workspace.sessionTabs().first().toMap().value("split").toBool());
        // Model a restart without keeping all the old WebEngine renderers alive
        // alongside their restored copies. Do not trigger another draft save.
        delete window;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        ChatHistory restoredChats(chatsPath, true);
        QVERIFY(restoredChats.select(queueChat));
        // Add a suspect page to the checkpoint to exercise selective recovery.
        auto interruptedTabs = workspace.sessionTabs();
        const auto activeRow = std::find_if(interruptedTabs.cbegin(), interruptedTabs.cend(), [](const QVariant &entry) {
            return entry.toMap().value("active").toBool();
        });
        QVERIFY(activeRow != interruptedTabs.cend());
        const auto primaryIndex = std::distance(interruptedTabs.cbegin(), activeRow);
        QVERIFY(primaryIndex > 0);
        const auto suspect = QString("http://127.0.0.1:1/skip-this");
        interruptedTabs.append(QVariantMap{{"url", suspect}});
        workspace.saveSessionTabs(interruptedTabs);
        Workspace restoredWorkspace(dir.filePath("workspace.ini"));
        QQmlApplicationEngine restoredEngine;
        configureWindow(restoredEngine, restoredWorkspace, restoredChats, QDir(dir.path()).dirName() + "-restored");
        restoredEngine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!restoredEngine.rootObjects().isEmpty());
        auto *restoredWindow = qobject_cast<QQuickWindow *>(restoredEngine.rootObjects().first());
        QVERIFY(restoredWindow);
        auto *recovery = restoredWindow->findChild<QObject *>("sessionRecoveryDialog");
        QVERIFY(recovery);
        QTRY_VERIFY(recovery->property("opened").toBool());
        QCOMPARE(restoredWindow->property("tabCount").toInt(), 0);
        auto *recoveryContent = recovery->property("contentItem").value<QQuickItem *>();
        QVERIFY(recoveryContent);
        auto *omit = item(recoveryContent, QString("recoverTab-%1").arg(interruptedTabs.size() - 1));
        QVERIFY(omit && QMetaObject::invokeMethod(omit, "click"));
        QCOMPARE(recovery->property("selectedCount").toInt(), interruptedTabs.size() - 1);
        auto *restore = item(recoveryContent, "restoreSession");
        QVERIFY(restore && QMetaObject::invokeMethod(restore, "click"));
        QTRY_VERIFY(!recovery->property("visible").toBool());
        QCOMPARE(restoredWindow->property("tabCount").toInt(), interruptedTabs.size() - 1);
        QVERIFY(!restoredWorkspace.session().contains(suspect));
        QCOMPARE(restoredWindow->property("activeIndex").toInt(), primaryIndex);
        QVERIFY(restoredWindow->property("splitVisible").toBool());
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "toggleSplit"));
        QTRY_VERIFY(!restoredWorkspace.sessionTabs().first().toMap().value("split").toBool());
        QCOMPARE(restoredWindow->property("tabCount").toInt(), restoredWorkspace.sessionTabs().size());
        const auto groups = restoredWindow->property("tabGroups").value<QJSValue>().toVariant().toList();
        QCOMPARE(groups.size(), 1);
        QCOMPARE(groups.first().toMap().value("name").toString(), QString("Cooling research"));
        QVERIFY(groups.first().toMap().value("collapsed").toBool());
        auto *restoredCompanion = item(restoredWindow->contentItem(), "companion");
        QVERIFY(restoredCompanion);
        QCOMPARE(restoredCompanion->property("chatId").toString(), queueChat);
        QCOMPARE(restoredCompanion->property("phase").toString(), QString("idle"));
        QVERIFY(!backend.busy());
        auto *runPageJob = item(restoredCompanion, "runQueuedMessage-0");
        QVERIFY(runPageJob && runPageJob->isVisible());
        QVERIFY(QMetaObject::invokeMethod(runPageJob, "click"));
        QTRY_VERIFY(restoredCompanion->property("status").toString().contains("page in the draft"));
        QVERIFY(agentProviders.setActiveProvider("claude"));
        runPageJob = item(restoredCompanion, "runQueuedMessage-0");
        QVERIFY(runPageJob && QMetaObject::invokeMethod(runPageJob, "click"));
        QTRY_VERIFY(restoredCompanion->property("status").toString().contains("provider changed"));
        QVERIFY(!backend.busy());
        QVERIFY(agentProviders.setActiveProvider("codex"));
        QVERIFY(!backend.busy());
        QCOMPARE(restoredChats.chat(queueChat).value("queue").toList().size(), 2);
        auto *runDocumentJob = item(restoredCompanion, "runQueuedMessage-1");
        QVERIFY(runDocumentJob && runDocumentJob->isVisible());
        QVERIFY(QMetaObject::invokeMethod(runDocumentJob, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(restoredCompanion->property("resultText").toString(),
                                  QString("Recovered the fit note."), 12000);
        QCOMPARE(restoredChats.chat(queueChat).value("queue").toList().size(), 1);
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "resumeChat", Q_ARG(QVariant, QVariant(pageChat))));
        auto *restoredChatStrip = item(restoredWindow->contentItem(), "chatPageStrip");
        QVERIFY(restoredChatStrip);
        QTRY_VERIFY(restoredChatStrip->isVisible());
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "toggleChatPages"));
        QTRY_COMPARE(restoredWindow->property("activeOwner").toString(), pageChat);
        auto *restoredPage = restoredWindow->property("page").value<QObject *>();
        QVERIFY(restoredPage);
        QTRY_COMPARE(restoredPage->property("url").toUrl(), ownedPage);
        QCOMPARE(restoredWorkspace.downloadFolder(), folderUrl);
        QVERIFY(!restoredWorkspace.askDownloadLocation());
        QCOMPARE(restoredWorkspace.downloadHistory().size(), 4);
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "openDownloads", Q_ARG(QVariant, QVariant(false))));
        auto *restoredDownloads = item(restoredWindow->contentItem(), "downloadsPane");
        QVERIFY(restoredDownloads);
        auto *forget = item(restoredDownloads, "removeDownloadEntry-" + chosenEntry);
        QTRY_VERIFY(forget && forget->isVisible());
        QVERIFY(QMetaObject::invokeMethod(forget, "click"));
        QTRY_COMPARE(restoredWorkspace.downloadHistory().size(), 3);
        QVERIFY(QFile::exists(chosenFile) && QFile::exists(downloadDirectory + "/fixture (1).txt"));
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "openDownloads", Q_ARG(QVariant, QVariant(true))));
        auto *resetFolder = item(restoredDownloads, "resetDownloadFolder");
        QTRY_VERIFY(resetFolder && resetFolder->isVisible());
        QVERIFY(QMetaObject::invokeMethod(resetFolder, "click"));
        QCOMPARE(restoredWorkspace.downloadDirectory(), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
        QVERIFY(restoredWorkspace.setDownloadFolder(folderUrl));

        QCOMPARE(restoredWorkspace.savedDelegations().size(), 1);
        QCOMPARE(restoredWorkspace.savedDelegations().first().toMap().value("planId").toString(), recoveryId);
        auto *tasksButton = item(restoredWindow->contentItem(), "taskHistoryButton");
        auto *restoredList = item(restoredWindow->contentItem(), "libraryList");
        QVERIFY(tasksButton && tasksButton->isVisible() && restoredList);
        QVERIFY(QMetaObject::invokeMethod(tasksButton, "click"));
        QQuickItem *savedPlanRow = nullptr;
        QTRY_VERIFY((savedPlanRow = item(restoredList, "savedPlanRow")) && savedPlanRow->isVisible());
        QVERIFY(QMetaObject::invokeMethod(savedPlanRow, "click"));
        auto *exportPlan = item(restoredWindow->contentItem(), "exportSavedPlan");
        QTRY_VERIFY(exportPlan && exportPlan->isVisible());
        QVERIFY(QMetaObject::invokeMethod(exportPlan, "click"));
        const auto exports = QDir(downloadDirectory).entryList({"waypoint-*.md"}, QDir::Files);
        QCOMPARE(exports.size(), 1);
        QFile savedMarkdown(QDir(downloadDirectory).filePath(exports.first()));
        QVERIFY(savedMarkdown.open(QIODevice::ReadOnly));
        const auto planText = savedMarkdown.readAll();
        QVERIFY(planText.contains("Alpha evidence retained.") && planText.contains("Beta link found"));
        auto *reviewPlan = item(restoredWindow->contentItem(), "reviewPlanFromHistory");
        QTRY_VERIFY(reviewPlan && reviewPlan->isVisible() && reviewPlan->isEnabled());
        const auto tabCountBeforeResume = restoredWindow->property("tabCount").toInt();
        QVERIFY(QMetaObject::invokeMethod(reviewPlan, "click"));
        QTRY_COMPARE(restoredCompanion->property("chatId").toString(), recoveryChat);
        auto *restoredTeam = restoredCompanion->property("browserTeam").value<QObject *>();
        QVERIFY(restoredTeam);
        QTRY_COMPARE(restoredTeam->property("phase").toString(), QString("approval"));
        QCOMPARE(restoredWindow->property("tabCount").toInt(), tabCountBeforeResume);
        auto *newSignIns = item(restoredCompanion, "useWorkerSiteSignIns");
        auto *resumeWorkers = item(restoredCompanion, "startBrowserWorkers");
        QVERIFY(newSignIns && newSignIns->isVisible() && !newSignIns->property("checked").toBool());
        QVERIFY(resumeWorkers && resumeWorkers->isVisible());
        auto *editRestoredPlan = item(restoredCompanion, "editDelegatedPlan");
        QVERIFY(editRestoredPlan && editRestoredPlan->isVisible());
        QVERIFY(QMetaObject::invokeMethod(editRestoredPlan, "click"));
        QQuickItem *saveRenamedPlan = nullptr;
        QTRY_VERIFY((saveRenamedPlan = item(restoredWindow->contentItem(), "savePlanRevision")) && saveRenamedPlan->isVisible());
        auto *renameWorker = item(restoredWindow->contentItem(), "planWorkerName-0");
        QVERIFY(renameWorker);
        renameWorker->setProperty("text", "Completed Alpha");
        QVERIFY(QMetaObject::invokeMethod(saveRenamedPlan, "click"));
        QTRY_VERIFY(!saveRenamedPlan->isVisible());
        const auto renamedAssignment = restoredWorkspace.savedDelegations().first().toMap().value("assignments")
            .toList().first().toMap();
        QCOMPARE(renamedAssignment.value("name").toString(), QString("Completed Alpha"));
        QVERIFY(renamedAssignment.value("checkpoint").toMap().value("complete").toBool());
        QVERIFY(QMetaObject::invokeMethod(resumeWorkers, "click"));
        auto *restoredRequests = item(restoredCompanion, "chatWorkerRequests");
        QVERIFY(restoredRequests);
        auto *restoredRequestMessage = item(restoredRequests, "workerRequestMessage");
        auto *restoredReply = item(restoredRequests, "workerRequestReply");
        auto *sendRestoredReply = item(restoredRequests, "answerWorkerRequest");
        QVERIFY(restoredRequestMessage && restoredReply && sendRestoredReply);
        QTRY_VERIFY(restoredRequests->isVisible());
        QCOMPARE(restoredRequestMessage->property("text").toString(), QString("Which socket should Beta fit?"));
        restoredReply->setProperty("text", "AM5");
        QVERIFY(QMetaObject::invokeMethod(sendRestoredReply, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(restoredCompanion->property("resultText").toString(),
                                  QString("Recovered both worker findings."), 12000);
        QCOMPARE(restoredWindow->property("tabCount").toInt(), tabCountBeforeResume + 1);
        QFile alphaCalls(dir.filePath("recovery-alpha-calls"));
        QVERIFY(alphaCalls.open(QIODevice::ReadOnly));
        QCOMPARE(alphaCalls.readAll(), QByteArray("alpha\n"));
        QTRY_VERIFY(restoredWorkspace.savedDelegations().isEmpty());

        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "resumeChat", Q_ARG(QVariant, QVariant(comparisonChat))));
        auto *restoredTableCard = item(restoredCompanion, "companionResultTable");
        QVERIFY(restoredTableCard);
        QTRY_VERIFY(restoredTableCard->isVisible());
        QCOMPARE(restoredWorkspace.reports().first().toMap().value("table").toMap(), storedTable);
        const auto matchingChats = restoredChats.search("Fixture cooler prices", false);
        QCOMPARE(matchingChats.size(), 1);
        QCOMPARE(matchingChats.first().toMap().value("id").toString(), comparisonChat);
        auto *artifactSection = item(restoredWindow->contentItem(), "librarySection");
        auto *artifactFilter = item(restoredWindow->contentItem(), "libraryFilter");
        QVERIFY(artifactFilter && artifactSection);
        restoredWindow->setProperty("libraryVisible", true);
        artifactSection->setProperty("currentIndex", 2);
        QVERIFY(QMetaObject::invokeMethod(artifactSection, "activated", Q_ARG(int, 2)));
        artifactFilter->setProperty("text", "Fixture cooler prices");
        QTRY_COMPARE(restoredList->property("count").toInt(), 1);
        QQuickItem *savedTableRow = nullptr;
        QTRY_VERIFY((savedTableRow = item(restoredList, "libraryRow")) && savedTableRow->isVisible());
        QVERIFY(QMetaObject::invokeMethod(savedTableRow, "click"));
        auto *savedTableCard = item(restoredWindow->contentItem(), "libraryResultTable");
        QTRY_VERIFY(savedTableCard && savedTableCard->isVisible());
        auto *openReportSources = item(savedTableCard, "openTableTabsButton");
        QTRY_VERIFY(openReportSources && openReportSources->isVisible());
        const auto beforeReportSources = restoredWindow->property("tabCount").toInt();
        const auto previousReportTab = restoredWindow->property("activeTabId");
        QVERIFY(QMetaObject::invokeMethod(openReportSources, "click"));
        QCOMPARE(restoredWindow->property("tabCount").toInt(), beforeReportSources + 1);
        QVERIFY(!restoredWindow->property("libraryVisible").toBool());
        QVERIFY(restoredWindow->property("activeOwner").toString().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "closeTab", Q_ARG(QVariant, restoredWindow->property("activeIndex"))));
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "chooseTab", Q_ARG(QVariant, previousReportTab)));

        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "navigate", Q_ARG(QVariant, QVariant("waypoint://skills"))));
        auto *restoredSkills = item(restoredWindow->contentItem(), "skillsPane");
        QVERIFY(restoredSkills && restoredSkills->isVisible());
        auto *restoredPrompt = item(restoredCompanion, "prompt");
        auto *restoredToggle = item(restoredCompanion, "includeSavedMemory");
        auto *slashSkills = item(restoredCompanion, "slashSkills");
        QVERIFY(restoredPrompt && restoredToggle && slashSkills);
        restoredWorkspace.selectCompanion("Writing");
        restoredPrompt->setProperty("text", "/Fit");
        QVERIFY(!slashSkills->isVisible());
        restoredWorkspace.selectCompanion("Build adviser");
        QTRY_VERIFY(slashSkills->isVisible());
        QVERIFY(QMetaObject::invokeMethod(slashSkills, "activated", Q_ARG(int, 0)));
        QCOMPARE(restoredPrompt->property("text").toString(), QString("Run my fit checklist"));
        restoredToggle->setProperty("checked", true);
        auto *runSkill = item(restoredCompanion, "runLoadedSkill");
        QVERIFY(runSkill && runSkill->isVisible() && runSkill->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(runSkill, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(restoredCompanion->property("resultText").toString(),
                                  QString("Use AM5 and compare delivery to Finland."), 12000);
        restoredToggle->setProperty("checked", false);
        restoredPrompt->setProperty("text", "Check disabled memory");
        QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(restoredCompanion->property("resultText").toString(),
                                  QString("Memory was left out."), 12000);
        if (qEnvironmentVariableIsSet("WAYPOINT_LIVE_MEMORY")) {
            qputenv("PATH", savedPath);
            QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "startNewChat"));
            restoredPrompt->setProperty("text", "Which socket and shipping destination do my saved notes specify? "
                                        "Return only the two values. Use the supplied notes and do not guess.");
            QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "start", Q_ARG(QVariant, QVariant("ask"))));
            QTRY_COMPARE_WITH_TIMEOUT(restoredCompanion->property("phase").toString(), QString("idle"), 45000);
            const auto response = restoredCompanion->property("resultText").toString();
            QVERIFY2(response.contains("AM5") && response.contains("Finland") && !response.contains("Writing-only"),
                     qPrintable(restoredCompanion->property("status").toString() + " " + response));
            qInfo("Signed-in Codex answered from saved profile and companion memory.");
            qputenv("PATH", dir.path().toUtf8() + ":" + savedPath);
        }

        TestFilePicker privatePicker;
        QQmlApplicationEngine privateEngine;
        configureWindow(privateEngine, restoredWorkspace, restoredChats, QDir(dir.path()).dirName() + "-private");
        privateEngine.rootContext()->setContextProperty("privateSession", true);
        privateEngine.rootContext()->setContextProperty("downloadPicker", &privatePicker);
        privateEngine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!privateEngine.rootObjects().isEmpty());
        auto *privateWindow = qobject_cast<QQuickWindow *>(privateEngine.rootObjects().first());
        QVERIFY(privateWindow);
        QVERIFY(!item(privateWindow->contentItem(), "workspaceDashboard"));
        auto *privateToggle = item(privateWindow->contentItem(), "toggleDashboard");
        auto *privatePanel = item(privateWindow->contentItem(), "compactDashboard");
        QVERIFY(privateToggle && !privateToggle->isVisible());
        QVERIFY(privatePanel && !privatePanel->isVisible());
        QVERIFY(QMetaObject::invokeMethod(privateWindow, "toggleFloatingDashboard"));
        QVERIFY(privateEngine.newQObject(privateWindow).property("floatingDashboard").isNull());
        QVERIFY(QMetaObject::invokeMethod(privateWindow, "navigate", Q_ARG(QVariant, QVariant(attachmentAddress + "private"))));
        QTRY_COMPARE(privatePicker.requested, QString("file"));
        const auto privateFile = alternateDirectory + "/private.txt";
        privatePicker.select(QUrl::fromLocalFile(privateFile));
        auto *privateDownloads = item(privateWindow->contentItem(), "downloadsPane");
        QVERIFY(privateDownloads);
        QTRY_COMPARE(privateDownloads->property("privateHistory").value<QJSValue>().toVariant().toList().size(), 1);
        QVERIFY(QFile::exists(privateFile));
        QCOMPARE(restoredWorkspace.downloadHistory().size(), 3);
        auto *privateCompanion = item(privateWindow->contentItem(), "companion");
        QVERIFY(privateCompanion);
        auto *privateMemory = item(privateCompanion, "includeSavedMemory");
        auto *privatePrompt = item(privateCompanion, "prompt");
        QVERIFY(privateMemory && !privateMemory->isVisible() && privatePrompt);
        auto *privateMentions = item(privateCompanion, "mentionPicker");
        QVERIFY(privateMentions);
        privatePrompt->setProperty("text", "@Prior");
        privatePrompt->setProperty("cursorPosition", 6);
        privatePrompt->forceActiveFocus();
        QVERIFY(!privateMentions->isVisible());
        privatePrompt->setProperty("text", "Check disabled memory");
        QVERIFY(QMetaObject::invokeMethod(privateCompanion, "start", Q_ARG(QVariant, QVariant("ask"))));
        QTRY_COMPARE_WITH_TIMEOUT(privateCompanion->property("resultText").toString(),
                                  QString("Memory was left out."), 12000);
        const auto privateStart = QString("http://127.0.0.1:%1/start").arg(server.serverPort());
        QVERIFY(QMetaObject::invokeMethod(privateWindow, "navigate", Q_ARG(QVariant, QVariant(privateStart))));
        QTRY_VERIFY(item(privateWindow->contentItem(), "browserPage")
                    && item(privateWindow->contentItem(), "browserPage")->property("title").toString() == "Start");
        const auto runsBeforePrivate = restoredWorkspace.runs();
        const auto profilePermissions = restoredWorkspace.browserPermissions();
        checkTaskPermissions(privateWindow, privateCompanion, true);
        QCOMPARE(restoredWorkspace.runs(), runsBeforePrivate);
        QCOMPARE(restoredWorkspace.browserPermissions(), profilePermissions);
        QVERIFY(privateEngine.newQObject(privateWindow).property("privateBrowserPermissions").isNull());

        const QVariant usageAddress("waypoint://settings/usage");
        QVERIFY(QMetaObject::invokeMethod(privateWindow, "navigate", Q_ARG(QVariant, usageAddress)));
        auto *privateUsage = item(privateWindow->contentItem(), "tokenUsagePane");
        QVERIFY(privateUsage && !privateUsage->isVisible());
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "navigate", Q_ARG(QVariant, usageAddress)));
        auto *usagePane = item(restoredWindow->contentItem(), "tokenUsagePane");
        QTRY_VERIFY(usagePane && usagePane->isVisible());
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "openUsage", Q_ARG(QVariant, QVariant(savedChat))));
        QCOMPARE(usagePane->property("chatId").toString(), savedChat);
        QQuickItem *inputUsage = nullptr;
        QTRY_VERIFY((inputUsage = item(usagePane, "tokenUsage-input")) && inputUsage->isVisible());
        const auto chatTokens = restoredWorkspace.tokenUsage(7, savedChat).value("totals").toMap().value("input").toLongLong();
        QVERIFY(chatTokens >= 100);
        QCOMPARE(inputUsage->property("text").toString(), QLocale().toString(chatTokens));
        auto *profileUsage = item(usagePane, "showProfileTokenUsage");
        QVERIFY(profileUsage && profileUsage->isVisible() && QMetaObject::invokeMethod(profileUsage, "click"));
        QVERIFY(usagePane->property("chatId").toString().isEmpty());

        const QUrl permissionSite("https://example.com");
        const auto location = static_cast<int>(QWebEnginePermission::PermissionType::Geolocation);
        QVERIFY(restoredWorkspace.setSitePermission(permissionSite, location, "block"));
        const QVariant permissionsAddress("waypoint://settings/site-permissions");
        QVERIFY(QMetaObject::invokeMethod(privateWindow, "navigate", Q_ARG(QVariant, permissionsAddress)));
        auto *privatePermissions = item(privateWindow->contentItem(), "sitePermissionsList");
        QVERIFY(privatePermissions && !privatePermissions->isVisible());
        QCOMPARE(privatePermissions->property("count").toInt(), 0);
        delete privateWindow;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "navigate", Q_ARG(QVariant, permissionsAddress)));
        auto *permissionList = item(restoredWindow->contentItem(), "sitePermissionsList");
        QTRY_VERIFY(permissionList && permissionList->isVisible());
        QTRY_COMPARE(permissionList->property("count").toInt(), 1);
        QQuickItem *resetPermission = nullptr;
        QTRY_VERIFY((resetPermission = item(permissionList, "resetSitePermission")) && resetPermission->isVisible());
        QVERIFY(QMetaObject::invokeMethod(resetPermission, "click"));
        QTRY_COMPARE(permissionList->property("count").toInt(), 0);
        QVERIFY(restoredWorkspace.sitePermission(permissionSite, location).isEmpty());

        // Verify Privacy pane accurately labels cookie clearing and clears cookies on the live WebEngine profile.
        const QVariant privacyAddress("waypoint://settings/privacy");
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "navigate", Q_ARG(QVariant, privacyAddress)));
        auto *privacyPane = item(restoredWindow->contentItem(), "privacyPane");
        QTRY_VERIFY(privacyPane && privacyPane->isVisible());
        auto *clearCookiesCheck = item(privacyPane, "clearCookiesCheck");
        QVERIFY(clearCookiesCheck);
        QCOMPARE(clearCookiesCheck->property("text").toString(), QStringLiteral("Cookies"));
        auto *clearBrowsingDataButton = item(privacyPane, "clearBrowsingDataButton");
        QVERIFY(clearBrowsingDataButton);

        auto *liveProfile = restoredWindow->findChild<QQuickWebEngineProfile *>(QStringLiteral("regularProfile"));
        if (!liveProfile)
            liveProfile = qobject_cast<QQuickWebEngineProfile *>(restoredWindow->property("regularProfile").value<QObject *>());
        QVERIFY(liveProfile);
        QVERIFY(!liveProfile->isOffTheRecord());
        auto *cookieStore = liveProfile->cookieStore();
        QVERIFY(cookieStore);
        const auto hasTestCookie = [](const QSignalSpy &spy) {
            for (const QList<QVariant> &args : spy) {
                if (!args.isEmpty() && args.first().value<QNetworkCookie>().name() == QByteArrayLiteral("waypoint_clear_test"))
                    return true;
            }
            return false;
        };
        QSignalSpy cookieAddedSpy(cookieStore, &QWebEngineCookieStore::cookieAdded);
        QSignalSpy cookieRemovedSpy(cookieStore, &QWebEngineCookieStore::cookieRemoved);
        cookieStore->loadAllCookies();
        QNetworkCookie testCookie(QByteArrayLiteral("waypoint_clear_test"), QByteArrayLiteral("1"));
        testCookie.setDomain(QStringLiteral("example.com"));
        testCookie.setPath(QStringLiteral("/"));
        cookieStore->setCookie(testCookie, QUrl(QStringLiteral("https://example.com/")));
        QTRY_VERIFY_WITH_TIMEOUT(hasTestCookie(cookieAddedSpy), 5000);
        QVERIFY(QMetaObject::invokeMethod(clearBrowsingDataButton, "click"));
        QTRY_VERIFY_WITH_TIMEOUT(hasTestCookie(cookieRemovedSpy), 5000);

        // Verify provider onboarding route opens cleanly with all 4 non-overlapping provider cards.
        const QVariant providersAddress("waypoint://settings/providers");
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "navigate", Q_ARG(QVariant, providersAddress)));
        auto *providerDialog = restoredWindow->findChild<QObject *>(QStringLiteral("providerOnboardingDialog"));
        QVERIFY(providerDialog);
        QTRY_VERIFY(providerDialog->property("visible").toBool());
        auto *providerContent = providerDialog->property("contentItem").value<QQuickItem *>();
        QVERIFY(providerContent);
        const QStringList expectedCardIds = {
            QStringLiteral("providerCard-codex"),
            QStringLiteral("providerCard-claude"),
            QStringLiteral("providerCard-gemini"),
            QStringLiteral("providerCard-antigravity"),
        };
        qreal previousBottom = -1.0;
        for (const QString &cardId : expectedCardIds) {
            QQuickItem *card = nullptr;
            QTRY_VERIFY2((card = item(providerContent, cardId)) != nullptr,
                         qPrintable(QStringLiteral("Missing provider card: ") + cardId));
            QTRY_VERIFY2(card->height() >= 50.0,
                         qPrintable(QStringLiteral("Collapsed provider card %1 height=%2").arg(cardId).arg(card->height())));
            if (previousBottom >= 0.0) {
                QVERIFY2(card->y() >= previousBottom - 0.5,
                         qPrintable(QStringLiteral("Overlapping provider card %1: y=%2 < prevBottom=%3")
                             .arg(cardId).arg(card->y()).arg(previousBottom)));
            }
            previousBottom = card->y() + card->height();
        }
        QVERIFY(QMetaObject::invokeMethod(providerDialog, "close"));
        QTRY_VERIFY(!providerDialog->property("visible").toBool());
        // Verify guided profile onboarding dialog (offer -> skip, Memory "Get to know me",
        // interview -> provider disclosure -> preview -> confirm save, and cleanup).
        {
            const QString memoryBefore = restoredWorkspace.memory();
            auto *onboardingDialog = restoredWindow->findChild<QObject *>(QStringLiteral("profileOnboardingDialog"));
            QVERIFY(onboardingDialog);
            QVERIFY(QMetaObject::invokeMethod(restoredWindow, "openProfileOnboarding",
                Q_ARG(QVariant, QVariant(true))));
            QTRY_VERIFY(onboardingDialog->property("visible").toBool());
            auto *onboardingContent = onboardingDialog->property("contentItem").value<QQuickItem *>();
            QVERIFY(onboardingContent);
            auto *skipOffer = item(onboardingContent, "skipProfileOnboarding");
            QVERIFY(skipOffer && QMetaObject::invokeMethod(skipOffer, "click"));
            QTRY_VERIFY(!onboardingDialog->property("visible").toBool());
            QCOMPARE(restoredWorkspace.memory(), memoryBefore);

            // Launch from Memory -> "Get to know me" button.
            QVERIFY(QMetaObject::invokeMethod(restoredWindow, "openMemory", Q_ARG(QVariant, QVariant(QString()))));
            auto *memoryButton = item(restoredWindow->contentItem(), "memoryGetToKnowMe");
            QVERIFY(memoryButton && memoryButton->isVisible());
            QVERIFY(QMetaObject::invokeMethod(memoryButton, "click"));
            QTRY_VERIFY(onboardingDialog->property("visible").toBool());

            auto *answerField = item(onboardingContent, "onboardingAnswerField");
            auto *finishEarly = item(onboardingContent, "onboardingFinishEarlyButton");
            QVERIFY(answerField && finishEarly);
            answerField->setProperty("text", QStringLiteral("Rasmus"));
            QTRY_VERIFY(finishEarly->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(finishEarly, "click"));

            auto *disclosure = item(onboardingContent, "onboardingProviderDisclosure");
            QVERIFY(disclosure && disclosure->isVisible());
            QVERIFY(disclosure->property("text").toString().contains(agentProviders.activeProviderName()));

            auto *previewDirect = item(onboardingContent, "onboardingPreviewDirectButton");
            QVERIFY(previewDirect && QMetaObject::invokeMethod(previewDirect, "click"));

            // Nothing written until Save to Memory is clicked.
            QCOMPARE(restoredWorkspace.memory(), memoryBefore);
            auto *saveOnboarding = item(onboardingContent, "onboardingSaveButton");
            QVERIFY(saveOnboarding && saveOnboarding->isEnabled());
            QVERIFY(QMetaObject::invokeMethod(saveOnboarding, "click"));
            QTRY_VERIFY(!onboardingDialog->property("visible").toBool());
            QVERIFY(restoredWorkspace.memory().contains(QStringLiteral("Preferred name: Rasmus")));

            // Restore prior memory state so subsequent checks are unaffected.
            QVERIFY(restoredWorkspace.saveMemory(QString(), memoryBefore));
        }

        // Verify upgraded page-agent.js handles ARIA checkboxes, number/date/contenteditable inputs,
        // press_key, and same-origin iframes in a live Qt WebEngine page.
        QTcpServer richSite;
        QVERIFY(richSite.listen(QHostAddress::LocalHost, 0));
        connect(&richSite, &QTcpServer::newConnection, &richSite, [&richSite]() {
            while (auto *sock = richSite.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [sock]() {
                    const QByteArray peeked = sock->peek(8192);
                    if (!peeked.contains("\r\n\r\n"))
                        return;
                    const QByteArray req = sock->readAll();
                    QByteArray body;
                    if (req.startsWith("GET /moodle-frame ")) {
                        body = "<!doctype html><html><body><p>CS-101 Midterm Exam 2026-05-14 09:00</p>"
                               "<button id='frame-btn' type='button'>View submission</button></body></html>";
                    } else {
                        body = "<!doctype html><html><head><title>Rich controls fixture</title></head><body>"
                               "<input id='max-price' type='number' aria-label='Max price'>"
                               "<input id='event-date' type='date' aria-label='Event date'>"
                               "<div id='notes' contenteditable='true' role='textbox' aria-label='Event notes' style='min-height:20px;min-width:80px'></div>"
                               "<div id='ram-filter' role='checkbox' aria-checked='false' tabindex='0' "
                               "onclick=\"this.setAttribute('aria-checked', this.getAttribute('aria-checked')==='true'?'false':'true')\">32GB RAM</div>"
                               "<p id='key-log'></p>"
                               "<form method='get'><input name='query' aria-label='Search'><button>Go</button></form>"
                               "<form><input type='password' aria-label='Password'><button type='button'>Continue</button></form>"
                               "<button type='button'>Buy now</button><button type='button'>Change password</button>"
                               "<button type='button'>Save changes</button><button type='button'>Pay now</button>"
                               "<script>document.getElementById('max-price').addEventListener('keydown', e => { document.getElementById('key-log').textContent = e.key; });</script>"
                               "<iframe src='/moodle-frame' width='300' height='120'></iframe>"
                               "</body></html>";
                    }
                    const QByteArray resp = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: "
                        + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                    sock->write(resp);
                    sock->disconnectFromHost();
                    connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
                });
            }
        });
        // The restored selection can still belong to a worker or another chat.
        // Give the controls fixture a regular tab with its own navigation.
        const QUrl richUrl(QStringLiteral("http://127.0.0.1:%1/deals").arg(richSite.serverPort()));
        QVariant richTab;
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "openTab", Q_RETURN_ARG(QVariant, richTab),
            Q_ARG(QVariant, QVariant(richUrl.toString())), Q_ARG(QVariant, QVariant(true)),
            Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant("")), Q_ARG(QVariant, QVariant(false)),
            Q_ARG(QVariant, QVariant(false)), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant(""))));
        QVERIFY(richTab.toInt() > 0);
        QCOMPARE(restoredWindow->property("activeTabId").toInt(), richTab.toInt());
        auto getRichPage = [restoredWindow]() -> QObject * {
            const QVariant value = restoredWindow->property("page");
            return value.canConvert<QJSValue>() ? value.value<QJSValue>().toQObject() : value.value<QObject *>();
        };
        QObject *richView = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((richView = getRichPage()), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(richView->property("url").toUrl(), richUrl, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!richView->property("loading").toBool(), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(richView->property("title").toString(), QString("Rich controls fixture"), 10000);

        auto runRichJs = [&](const QString &script, QVariant *resultOut) {
            *resultOut = QVariant();
            QJSValue box = restoredEngine.newObject();
            box.setProperty(QStringLiteral("done"), false);
            QJSValue runner = restoredEngine.evaluate(
                QStringLiteral("(function(view, code, box) { view.runJavaScript(code, 1, function(val) { box.result = val; box.done = true; }); })"));
            QVERIFY(!runner.isError());
            const QJSValue callRes = runner.call({restoredEngine.newQObject(richView), QJSValue(script), box});
            QVERIFY(!callRes.isError());
            QTRY_VERIFY_WITH_TIMEOUT(box.property(QStringLiteral("done")).toBool(), 5000);
            *resultOut = box.property(QStringLiteral("result")).toVariant();
        };

        // Wait briefly for the same-origin iframe to finish loading and appear in pageAgentStep snapshot.
        QVariant snapVar;
        QVariantMap snap;
        QTRY_VERIFY2_WITH_TIMEOUT(([&]() {
            runRichJs(restoredWorkspace.pageScript(), &snapVar);
            snap = snapVar.toMap();
            return snap.value(QStringLiteral("text")).toString().contains(QStringLiteral("CS-101 Midterm Exam"));
        })(), qPrintable(QString::fromUtf8(QJsonDocument::fromVariant(snap).toJson(QJsonDocument::Compact))), 5000);

        const QString snapId = snap.value(QStringLiteral("id")).toString();
        const QVariantList richControls = snap.value(QStringLiteral("controls")).toList();
        auto findControlId = [&](const QString &kind, const QString &label) -> int {
            for (const QVariant &entry : richControls) {
                const QVariantMap map = entry.toMap();
                if (map.value(QStringLiteral("kind")).toString() == kind
                    && map.value(QStringLiteral("label")).toString() == label) {
                    return map.value(QStringLiteral("id")).toInt();
                }
            }
            return -1;
        };
        const int priceId = findControlId(QStringLiteral("type"), QStringLiteral("Max price"));
        const int dateId = findControlId(QStringLiteral("type"), QStringLiteral("Event date"));
        const int notesId = findControlId(QStringLiteral("type"), QStringLiteral("Event notes"));
        const int ramId = findControlId(QStringLiteral("click"), QStringLiteral("32GB RAM"));
        const int frameBtnId = findControlId(QStringLiteral("click"), QStringLiteral("View submission"));
        QVERIFY(priceId > 0);
        QVERIFY(dateId > 0);
        QVERIFY(notesId > 0);
        QVERIFY(ramId > 0);
        QVERIFY(frameBtnId > 0);

        // Execute type on number, date, and contenteditable, click on ARIA checkbox, and press_key Enter.
        QVariant stepOut;
        for (const QString &label : QStringList{"Go", "Continue", "Buy now", "Change password", "Save changes", "Pay now"}) {
            const int id = findControlId("click", label);
            QVERIFY2(id > 0, qPrintable(label));
            const QVariantMap action{{"kind", "click"}, {"target", id}, {"automatic", true}};
            QCOMPARE(restoredWorkspace.browserActionDecision({{"click", "allow"}}, action, richControls), QString("ask"));
            runRichJs(restoredWorkspace.pageScript(action, snapId), &stepOut);
            QVERIFY2(stepOut.toMap().value("reviewRequired").toBool(), qPrintable(label));
        }
        QCOMPARE(findControlId("type", "Password"), -1);
        runRichJs(restoredWorkspace.pageScript({{"kind", "press_key"}, {"target", findControlId("type", "Search")},
                                               {"value", "Enter"}, {"automatic", true}}, snapId), &stepOut);
        QVERIFY(stepOut.toMap().value("reviewRequired").toBool());
        runRichJs(restoredWorkspace.pageScript({{QStringLiteral("kind"), QStringLiteral("type")}, {QStringLiteral("target"), priceId}, {QStringLiteral("value"), QStringLiteral("1400")}}, snapId), &stepOut);
        QVERIFY(stepOut.toMap().value(QStringLiteral("done")).toBool());
        runRichJs(restoredWorkspace.pageScript({{QStringLiteral("kind"), QStringLiteral("type")}, {QStringLiteral("target"), dateId}, {QStringLiteral("value"), QStringLiteral("2026-05-14")}}, snapId), &stepOut);
        QVERIFY(stepOut.toMap().value(QStringLiteral("done")).toBool());
        runRichJs(restoredWorkspace.pageScript({{QStringLiteral("kind"), QStringLiteral("type")}, {QStringLiteral("target"), notesId}, {QStringLiteral("value"), QStringLiteral("Bring calculator")}}, snapId), &stepOut);
        QVERIFY(stepOut.toMap().value(QStringLiteral("done")).toBool());
        runRichJs(restoredWorkspace.pageScript({{QStringLiteral("kind"), QStringLiteral("click")}, {QStringLiteral("target"), ramId}}, snapId), &stepOut);
        QVERIFY(stepOut.toMap().value(QStringLiteral("done")).toBool());
        runRichJs(restoredWorkspace.pageScript({{QStringLiteral("kind"), QStringLiteral("press_key")}, {QStringLiteral("target"), priceId}, {QStringLiteral("value"), QStringLiteral("Enter")}}, snapId), &stepOut);
        QVERIFY(stepOut.toMap().value(QStringLiteral("done")).toBool());

        // Re-inspect and confirm values & ARIA state persisted in the live DOM.
        runRichJs(restoredWorkspace.pageScript(), &snapVar);
        const QVariantMap afterSnap = snapVar.toMap();
        QVERIFY(afterSnap.value(QStringLiteral("text")).toString().contains(QStringLiteral("Enter")));
        bool sawPrice = false, sawDate = false, sawNotes = false, sawRamChecked = false;
        for (const QVariant &entry : afterSnap.value(QStringLiteral("controls")).toList()) {
            const QVariantMap map = entry.toMap();
            const QString label = map.value(QStringLiteral("label")).toString();
            if (label == QStringLiteral("Max price") && map.value(QStringLiteral("value")).toString() == QStringLiteral("1400"))
                sawPrice = true;
            if (label == QStringLiteral("Event date") && map.value(QStringLiteral("value")).toString() == QStringLiteral("2026-05-14"))
                sawDate = true;
            if (label == QStringLiteral("Event notes") && map.value(QStringLiteral("value")).toString() == QStringLiteral("Bring calculator"))
                sawNotes = true;
            if (label == QStringLiteral("32GB RAM") && map.value(QStringLiteral("checked")).toBool())
                sawRamChecked = true;
        }
        QVERIFY(sawPrice);
        QVERIFY(sawDate);
        QVERIFY(sawNotes);
        QVERIFY(sawRamChecked);

        // Verify live visual step highlight overlay renders cleanly, clears on snapshot, and never leaks into text.
        const QString afterSnapId = afterSnap.value(QStringLiteral("id")).toString();
        runRichJs(restoredWorkspace.pageScript({{QStringLiteral("kind"), QStringLiteral("highlight")}, {QStringLiteral("target"), priceId}, {QStringLiteral("value"), QStringLiteral("Enter Max price")}}, afterSnapId), &stepOut);
        QVERIFY(stepOut.toMap().value(QStringLiteral("done")).toBool());
        QVariant overlayCount;
        runRichJs(QStringLiteral("document.querySelectorAll('[data-waypoint-overlay=\"1\"]').length"), &overlayCount);
        QVERIFY(overlayCount.toInt() >= 1);
        runRichJs(restoredWorkspace.pageScript({{QStringLiteral("kind"), QStringLiteral("clear_highlight")}}), &stepOut);
        QVERIFY(stepOut.toMap().value(QStringLiteral("done")).toBool());
        runRichJs(QStringLiteral("document.querySelectorAll('[data-waypoint-overlay=\"1\"]').length"), &overlayCount);
        QCOMPARE(overlayCount.toInt(), 0);
        // Re-highlight and confirm fresh inspection clears the overlay and excludes it from extracted text.
        runRichJs(restoredWorkspace.pageScript({{QStringLiteral("kind"), QStringLiteral("highlight")}, {QStringLiteral("target"), priceId}, {QStringLiteral("value"), QStringLiteral("SecretOverlayBadge")}}, afterSnapId), &stepOut);
        QVERIFY(stepOut.toMap().value(QStringLiteral("done")).toBool());
        runRichJs(restoredWorkspace.pageScript(), &snapVar);
        QVERIFY(!snapVar.toMap().value(QStringLiteral("text")).toString().contains(QStringLiteral("SecretOverlayBadge")));

        // Verify Collected items card and Export .ics button render when TaskScratchpad has items for the active chat.
        const QString companionChatId = restoredCompanion->property("chatId").toString();
        const QVariantMap addedDeal = taskScratchpad.addItemFromJson(
            companionChatId.isEmpty() ? QStringLiteral("active") : companionChatId,
            QStringLiteral("{\"title\":\"CS-101 Midterm Exam\",\"category\":\"event\",\"fields\":{\"date\":\"2026-05-14\",\"startTime\":\"09:00\"}}"));
        QVERIFY(addedDeal.value(QStringLiteral("ok")).toBool());
        auto *collectedCard = item(restoredWindow->contentItem(), "collectedItemsCard");
        QTRY_VERIFY(collectedCard && collectedCard->isVisible());
        auto *exportIcsBtn = item(collectedCard, "exportCollectedIcs");
        QTRY_VERIFY(exportIcsBtn && exportIcsBtn->isVisible());

        // Verify sortable ResultTableCard column sorting, sorted inline cell editing (updating sourceIndex, not display row),
        // and automatic persistence back to ChatHistory.
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "resumeChat", Q_ARG(QVariant, QVariant(comparisonChat))));
        auto *companionTable = item(restoredCompanion, "companionResultTable");
        QVERIFY(companionTable);
        // The two memory requests above have already added non-table replies.
        // Expand the earlier comparison using the same control as the user.
        QCOMPARE(restoredCompanion->property("chatId").toString(), comparisonChat);
        QTRY_VERIFY(!companionTable->isVisible());
        auto *toggleEarlierTableBtn = item(restoredCompanion, "toggleEarlierTableButton");
        QTRY_VERIFY(toggleEarlierTableBtn && toggleEarlierTableBtn->isVisible());
        QVERIFY(QMetaObject::invokeMethod(toggleEarlierTableBtn, "click"));
        QTRY_VERIFY(companionTable->isVisible());
        auto *colHeader = item(companionTable, "resultColumnHeader-1");
        QVERIFY(colHeader);
        QCOMPARE(companionTable->property("sortColumn").toInt(), -1);
        QVERIFY(QMetaObject::invokeMethod(colHeader, "click"));
        QCOMPARE(companionTable->property("sortColumn").toInt(), 1);
        QCOMPARE(companionTable->property("sortDescending").toBool(), false);
        QVERIFY(QMetaObject::invokeMethod(colHeader, "click"));
        QCOMPARE(companionTable->property("sortDescending").toBool(), true);
        // Descending by Price puts Beta (99, sourceIndex 1) at displayed row 0 and Alpha (79, sourceIndex 0) at row 1.
        companionTable->setProperty("editingCells", true);
        auto *editNote = item(companionTable, "resultEditPersistenceNote");
        QTRY_VERIFY(editNote && editNote->isVisible());
        QVERIFY(editNote->property("text").toString().contains(QStringLiteral("saved automatically")));
        auto *sortedCell01 = item(companionTable, "resultCellEditor-0-1");
        QTRY_VERIFY(sortedCell01 && sortedCell01->isVisible());
        QCOMPARE(sortedCell01->property("text").toString(), QStringLiteral("99"));
        sortedCell01->setProperty("text", QStringLiteral("105"));
        QVERIFY(QMetaObject::invokeMethod(sortedCell01, "editingFinished"));
        // Verify Beta (source row 1) updated to 105 while Alpha (source row 0) stayed 79, and persisted in ChatHistory.
        QVariantList persistedRows;
        for (const QVariant &turnVar : restoredChats.chat(comparisonChat).value("turns").toList()) {
            const auto rows = turnVar.toMap().value("table").toMap().value("rows").toList();
            if (!rows.isEmpty())
                persistedRows = rows;
        }
        QCOMPARE(persistedRows.size(), 2);
        QCOMPARE(persistedRows.at(0).toMap().value("cells").toStringList(), (QStringList{"Alpha", "79"}));
        QCOMPARE(persistedRows.at(1).toMap().value("cells").toStringList(), (QStringList{"Beta", "105"}));
        QCOMPARE(companionTable->property("sortColumn").toInt(), 1);
        QCOMPARE(companionTable->property("sortDescending").toBool(), true);
        QCOMPARE(companionTable->property("editingCells").toBool(), true);
        companionTable->setProperty("editingCells", false);

        // Verify ResultTableCard "Open tabs" button, AgentPane.openComparisonTabs deduplication, and progress banner helpers.
        const int prevActiveTabId = restoredWindow->property("activeTabId").toInt();
        auto *openTableTabsBtn = item(companionTable, "openTableTabsButton");
        QTRY_VERIFY(openTableTabsBtn && openTableTabsBtn->isVisible());
        const int tabsBeforeOpenAll = restoredWindow->property("tabCount").toInt();
        QVERIFY(QMetaObject::invokeMethod(openTableTabsBtn, "click"));
        QCOMPARE(restoredWindow->property("tabCount").toInt(), tabsBeforeOpenAll + 1);
        QVariant openedCountVar;
        const QVariantList sampleUrls{
            QStringLiteral("https://example.com/compare-a"),
            QStringLiteral("https://example.com/compare-b"),
            QStringLiteral("https://example.com/compare-a"),
            QStringLiteral("file:///etc/passwd")
        };
        QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "openComparisonTabs",
            Q_RETURN_ARG(QVariant, openedCountVar), Q_ARG(QVariant, QVariant(sampleUrls))));
        QCOMPARE(openedCountVar.toInt(), 2);
        QCOMPARE(restoredWindow->property("tabCount").toInt(), tabsBeforeOpenAll + 3);
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "chooseTab", Q_ARG(QVariant, prevActiveTabId)));
        auto *progressBanner = item(restoredCompanion, "companionProgressBanner");
        QVERIFY(progressBanner && !progressBanner->isVisible());
        QVariant elapsedShort, elapsedLong;
        QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "formatElapsed",
            Q_RETURN_ARG(QVariant, elapsedShort), Q_ARG(QVariant, QVariant(18))));
        QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "formatElapsed",
            Q_RETURN_ARG(QVariant, elapsedLong), Q_ARG(QVariant, QVariant(72))));
        QCOMPARE(elapsedShort.toString(), QStringLiteral("18s"));
        QCOMPARE(elapsedLong.toString(), QStringLiteral("1m 12s"));

        // Verify contextual follow-up suggestion chips render on completed chat and prefill without firing unsolicited runs.
        auto *followupRow = item(restoredCompanion, "followupSuggestionsRow");
        QTRY_VERIFY(followupRow && followupRow->isVisible());
        auto *followupChip0 = item(followupRow, "followupChip-0");
        QTRY_VERIFY(followupChip0 && followupChip0->isVisible());
        QVERIFY(QMetaObject::invokeMethod(followupChip0, "click"));
        auto *followupPrompt = item(restoredCompanion, "prompt");
        QVERIFY(followupPrompt && !followupPrompt->property("text").toString().trimmed().isEmpty());
        QCOMPARE(restoredCompanion->property("phase").toString(), QStringLiteral("idle"));

        // Verify composer auto-expands with multi-line text, caps cleanly, and keeps Send/Run workflow
        // pinned within companion's visible bounds even when ResultTableCard and follow-up chips are visible.
        auto *promptScroll = item(restoredCompanion, "promptScroll");
        QVERIFY(promptScroll && promptScroll->isVisible());
        auto *composerSend = item(restoredCompanion, "runLoadedSkill");
        if (!composerSend)
            composerSend = item(restoredCompanion, "sendCompanionMessage");
        QVERIFY(composerSend && composerSend->isVisible());
        const QString savedDraft = followupPrompt->property("text").toString();
        followupPrompt->setProperty("text", QStringLiteral("Short"));
        QTRY_VERIFY(promptScroll->height() <= 64.0);
        const qreal shortPromptHeight = promptScroll->height();
        followupPrompt->setProperty("text", QStringLiteral("Line 1\nLine 2\nLine 3\nLine 4\nLine 5"));
        QTRY_VERIFY(promptScroll->height() > shortPromptHeight + 10.0);
        followupPrompt->setProperty("text", QStringLiteral("1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15"));
        QTRY_VERIFY(promptScroll->height() <= 161.0);
        const QPointF promptBottom = promptScroll->mapToItem(restoredCompanion, QPointF(0, promptScroll->height()));
        const QPointF sendBottom = composerSend->mapToItem(restoredCompanion, QPointF(0, composerSend->height()));
        QVERIFY2(promptBottom.y() <= restoredCompanion->height() + 1.0,
                 qPrintable(QStringLiteral("Composer prompt clipped: bottom=%1 > companion.height=%2")
                     .arg(promptBottom.y()).arg(restoredCompanion->height())));
        QVERIFY2(sendBottom.y() <= restoredCompanion->height() + 1.0,
                 qPrintable(QStringLiteral("Composer send button clipped: bottom=%1 > companion.height=%2")
                     .arg(sendBottom.y()).arg(restoredCompanion->height())));
        followupPrompt->setProperty("text", savedDraft);

        // A collapsed table can be reopened without losing the saved edit.
        QVERIFY(QMetaObject::invokeMethod(toggleEarlierTableBtn, "click"));
        QTRY_VERIFY(!companionTable->isVisible());
        QVERIFY(QMetaObject::invokeMethod(toggleEarlierTableBtn, "click"));
        QTRY_VERIFY(companionTable->isVisible());
        const auto reopenedTable = restoredEngine.newQObject(companionTable).property("table").toVariant().toMap();
        const auto reopenedRows = reopenedTable.value("rows").toList();
        QCOMPARE(reopenedRows.size(), 2);
        QCOMPARE(reopenedRows.at(1).toMap().value("cells").toStringList(), (QStringList{"Beta", "105"}));

        // Verify live media capture indicator + one-click Stop button, tab mute toggle, and tab hover preview metadata.
        const int activeRichTabId = restoredWindow->property("activeTabId").toInt();
        QVariant previewVar;
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "tabPreviewInfo", Q_RETURN_ARG(QVariant, previewVar), Q_ARG(QVariant, activeRichTabId)));
        const QVariantMap previewMap = previewVar.toMap();
        QVERIFY(!previewMap.value(QStringLiteral("title")).toString().isEmpty());
        QVERIFY(!previewMap.value(QStringLiteral("summary")).toString().isEmpty());
        richView->setProperty("capturingScreen", true);
        auto *stopCaptureBtn = item(restoredWindow->contentItem(), "stopMediaCaptureButton");
        QTRY_VERIFY(stopCaptureBtn && stopCaptureBtn->isVisible());
        QVERIFY(stopCaptureBtn->property("text").toString().contains(QStringLiteral("Screen")));
        QVERIFY(QMetaObject::invokeMethod(stopCaptureBtn, "click"));
        QTRY_VERIFY(!richView->property("capturingScreen").toBool());
        QTRY_VERIFY(!stopCaptureBtn->isVisible());
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "toggleTabMute", Q_ARG(QVariant, activeRichTabId)));
        QCOMPARE(richView->property("muted").toBool(), true);
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "toggleTabMute", Q_ARG(QVariant, activeRichTabId)));
        QCOMPARE(richView->property("muted").toBool(), false);

        // Verify BrowserTab renderer crash recovery overlay appears and resets cleanly on Reload tab.
        QTRY_VERIFY(!richView->property("loading").toBool());
        const auto *meta = richView->metaObject();
        const auto exits = meta->enumerator(meta->indexOfEnumerator("RenderProcessTerminationStatus"));
        QVERIFY(exits.isValid());
        const auto rendererExit = [&](const char *name) {
            const int code = exits.keyToValue(name);
            return code >= 0 && QMetaObject::invokeMethod(richView, "handleRendererExit", Q_ARG(QVariant, QVariant(code)));
        };
        QVERIFY(rendererExit("NormalTerminationStatus"));
        QVERIFY(!richView->property("crashed").toBool());
        richView->setProperty("capturingMic", true);
        richView->setProperty("capturingCamera", true);
        richView->setProperty("capturingScreen", true);
        QVERIFY(rendererExit("CrashedTerminationStatus"));
        QVERIFY(!richView->property("capturingMedia").toBool());
        QVERIFY(richView->property("crashStatus").toString().contains("crashed"));
        auto *crashOverlay = item(qobject_cast<QQuickItem *>(richView), "tabCrashOverlay");
        QTRY_VERIFY(crashOverlay && crashOverlay->isVisible());
        auto *reloadCrashed = item(crashOverlay, "reloadCrashedTab");
        QVERIFY(reloadCrashed && reloadCrashed->isVisible());
        QVERIFY(QMetaObject::invokeMethod(reloadCrashed, "click"));
        QTRY_VERIFY(!richView->property("crashed").toBool());

        // Verify live permission-gated agent mcp_call (ask -> approve -> live HTTP call -> feedback -> done, and block).
        QTcpServer liveMcpServer;
        QVERIFY(liveMcpServer.listen(QHostAddress::LocalHost, 0));
        int mcpCallCount = 0;
        connect(&liveMcpServer, &QTcpServer::newConnection, &liveMcpServer, [&liveMcpServer, &mcpCallCount]() {
            while (liveMcpServer.hasPendingConnections()) {
                QTcpSocket *sock = liveMcpServer.nextPendingConnection();
                auto buf = std::make_shared<QByteArray>();
                connect(sock, &QTcpSocket::readyRead, sock, [sock, buf, &mcpCallCount]() {
                    buf->append(sock->readAll());
                    const int sep = buf->indexOf("\r\n\r\n");
                    if (sep < 0)
                        return;
                    const QByteArray header = buf->left(sep);
                    int contentLen = 0;
                    for (const QByteArray &line : header.split('\n')) {
                        if (line.toLower().startsWith("content-length:"))
                            contentLen = line.mid(15).trimmed().toInt();
                    }
                    const QByteArray body = buf->mid(sep + 4);
                    if (body.size() < contentLen)
                        return;
                    const QJsonObject req = QJsonDocument::fromJson(body).object();
                    const QString method = req.value(QStringLiteral("method")).toString();
                    const int id = req.value(QStringLiteral("id")).toInt();
                    QJsonObject result;
                    if (method == QStringLiteral("initialize")) {
                        result = QJsonObject{{QStringLiteral("protocolVersion"), QStringLiteral("2025-03-26")}};
                    } else if (method == QStringLiteral("tools/list")) {
                        result = QJsonObject{{QStringLiteral("tools"), QJsonArray{
                            QJsonObject{{QStringLiteral("name"), QStringLiteral("lookup_price")},
                                        {QStringLiteral("description"), QStringLiteral("Look up live deal price")}}
                        }}};
                    } else if (method == QStringLiteral("tools/call")) {
                        ++mcpCallCount;
                        result = QJsonObject{{QStringLiteral("content"), QJsonArray{
                            QJsonObject{{QStringLiteral("type"), QStringLiteral("text")},
                                        {QStringLiteral("text"), QStringLiteral("MCP-PRICE-899")}}
                        }}};
                    }
                    const QByteArray payload = QJsonDocument(QJsonObject{
                        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                        {QStringLiteral("id"), id},
                        {QStringLiteral("result"), result}
                    }).toJson(QJsonDocument::Compact);
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(payload.size()) + "\r\nConnection: close\r\n\r\n" + payload);
                    sock->disconnectFromHost();
                    connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
                });
            }
        });
        const QString liveMcpEndpoint = QStringLiteral("http://127.0.0.1:%1/mcp").arg(liveMcpServer.serverPort());
        const QString liveMcpServerId = mcpClient.addServer(QStringLiteral("Live Deal MCP"), liveMcpEndpoint)
                                            .value(QStringLiteral("id")).toString();
        QVERIFY(!liveMcpServerId.isEmpty());
        QSignalSpy mcpDiscSpy(&mcpClient, &McpClient::discoveryFinished);
        mcpClient.discoverTools(liveMcpServerId);
        QTRY_COMPARE_WITH_TIMEOUT(mcpDiscSpy.size(), 1, 5000);
        QCOMPARE(mcpDiscSpy.last().at(1).toBool(), true);
        QCOMPARE(mcpClient.toolPermission(liveMcpServerId, QStringLiteral("lookup_price")), QStringLiteral("ask"));

        // Run an operate turn that proposes mcp_call; must pause for approval before calling HTTP server.
        QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "startNewChat"));
        followupPrompt->setProperty("text", QStringLiteral("Check MCP price tool"));
        QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "start", Q_ARG(QVariant, QVariant("operate"))));
        QTRY_COMPARE_WITH_TIMEOUT(restoredCompanion->property("phase").toString(), QStringLiteral("approval"), 10000);
        QCOMPARE(mcpCallCount, 0);
        auto *approveMcpBtn = item(restoredCompanion, "approvePageStep");
        QTRY_VERIFY(approveMcpBtn && approveMcpBtn->isVisible());
        QVERIFY(QMetaObject::invokeMethod(approveMcpBtn, "click"));
        QTRY_COMPARE_WITH_TIMEOUT(restoredCompanion->property("phase").toString(), QStringLiteral("idle"), 10000);
        QCOMPARE(mcpCallCount, 1);
        QCOMPARE(restoredCompanion->property("resultText").toString(), QStringLiteral("MCP verified price: 899 EUR"));

        // Blocking the tool prevents execution and surfaces a clear permission block status.
        QVERIFY(mcpClient.setToolPermission(liveMcpServerId, QStringLiteral("lookup_price"), QStringLiteral("block")));
        followupPrompt->setProperty("text", QStringLiteral("Check blocked MCP tool:") + liveMcpServerId);
        QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "start", Q_ARG(QVariant, QVariant("operate"))));
        QTRY_COMPARE_WITH_TIMEOUT(restoredCompanion->property("phase").toString(), QStringLiteral("idle"), 10000);
        QCOMPARE(mcpCallCount, 1);
        QVERIFY(restoredCompanion->property("status").toString().contains(QStringLiteral("MCP permissions block")));
        QVERIFY(mcpClient.removeServer(liveMcpServerId));

        // Verify Quick workflows launcher renders on an empty chat and loads a showcase playbook.
        QVERIFY(QMetaObject::invokeMethod(restoredCompanion, "startNewChat"));
        auto *starterCard = item(restoredCompanion, "starterWorkflowsCard");
        QTRY_VERIFY(starterCard && starterCard->isVisible());
        auto *quickWorkflowBtn = item(starterCard, "quickWorkflow-0");
        QVERIFY(quickWorkflowBtn && quickWorkflowBtn->isVisible());
        QVERIFY(QMetaObject::invokeMethod(quickWorkflowBtn, "click"));
        auto *quickPrompt = item(restoredCompanion, "prompt");
        QVERIFY(quickPrompt);
        QVERIFY(quickPrompt->property("text").toString().contains(QStringLiteral("laptop deals")));
        QCOMPARE(restoredCompanion->property("workflowMode").toString(), QStringLiteral("operate"));

        // Verify waypoint://settings/mcp and waypoint://projects routes render cleanly with zero QML warnings.
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "navigate", Q_ARG(QVariant, QVariant("waypoint://settings/mcp"))));
        auto *mcpPane = item(restoredWindow->contentItem(), "mcpPane");
        QTRY_VERIFY(mcpPane && mcpPane->isVisible());
        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "navigate", Q_ARG(QVariant, QVariant("waypoint://projects"))));
        auto *projectsPane = item(restoredWindow->contentItem(), "projectsPane");
        QTRY_VERIFY(projectsPane && projectsPane->isVisible());

        // Verify project delete requires confirmation dialog before removing the project.
        QVERIFY(libraryProjects.createProject(QStringLiteral("Keep Or Delete"), QStringLiteral("Desc")).value(QStringLiteral("ok")).toBool());
        QCOMPARE(libraryProjects.projects().size(), 1);
        auto *delProjBtn = item(projectsPane, "deleteProjectButton");
        QTRY_VERIFY(delProjBtn && delProjBtn->isVisible());
        QVERIFY(QMetaObject::invokeMethod(delProjBtn, "click"));
        auto *delProjDialog = restoredWindow->findChild<QObject *>(QStringLiteral("deleteProjectDialog"));
        QVERIFY(delProjDialog);
        QTRY_VERIFY(delProjDialog->property("visible").toBool());
        // Project must still exist until explicitly confirmed.
        QCOMPARE(libraryProjects.projects().size(), 1);
        QVERIFY(QMetaObject::invokeMethod(delProjDialog, "reject"));
        QTRY_VERIFY(!delProjDialog->property("visible").toBool());
        QCOMPARE(libraryProjects.projects().size(), 1);
        QVERIFY(QMetaObject::invokeMethod(delProjBtn, "click"));
        QTRY_VERIFY(delProjDialog->property("visible").toBool());
        auto *confirmDelBtn = restoredWindow->findChild<QObject *>(QStringLiteral("confirmDeleteProjectButton"));
        QVERIFY(confirmDelBtn);
        QVERIFY(QMetaObject::invokeMethod(confirmDelBtn, "click"));
        QTRY_COMPARE(libraryProjects.projects().size(), 0);

        QVERIFY(QMetaObject::invokeMethod(restoredWindow, "navigate", Q_ARG(QVariant, QVariant("waypoint://settings/extensions"))));
        auto *extensionsPane = item(restoredWindow->contentItem(), "extensionsPane");
        QTRY_VERIFY(extensionsPane && extensionsPane->isVisible());

        // Verify ExtensionRegistry never falsely claims Loaded in WebEngine before loadFinished,
        // and accurately reports real Qt WebEngine loadFinished status (success or error).
        const QString liveExtDir = dir.filePath(QStringLiteral("live-mv3-ext"));
        QVERIFY(QDir().mkpath(liveExtDir));
        {
            QFile mf(liveExtDir + QStringLiteral("/manifest.json"));
            QVERIFY(mf.open(QIODevice::WriteOnly | QIODevice::Truncate));
            mf.write("{\"manifest_version\":3,\"name\":\"Live Test Ext\",\"version\":\"1.0.0\"}");
        }
        const QVariantMap liveInst = extensionRegistry.installUnpacked(liveExtDir);
        QVERIFY(liveInst.value(QStringLiteral("ok")).toBool());
        const QString liveExtId = liveInst.value(QStringLiteral("id")).toString();
        const QVariantMap immediateState = extensionRegistry.extensions().first().toMap();
        QCOMPARE(immediateState.value(QStringLiteral("loadedInEngine")).toBool(), false);
        QVERIFY(immediateState.value(QStringLiteral("status")).toString() != QStringLiteral("Loaded in WebEngine"));
        QTRY_VERIFY_WITH_TIMEOUT(
            !extensionRegistry.extensions().first().toMap().value(QStringLiteral("loadRequested")).toBool(),
            5000);
        const QVariantMap finalState = extensionRegistry.extensions().first().toMap();
        if (finalState.value(QStringLiteral("loadedInEngine")).toBool()) {
            QCOMPARE(finalState.value(QStringLiteral("status")).toString(), QStringLiteral("Loaded in WebEngine"));
        } else {
            QVERIFY(finalState.value(QStringLiteral("status")).toString() != QStringLiteral("Loaded in WebEngine"));
            QVERIFY(!finalState.value(QStringLiteral("status")).toString().isEmpty());
        }
        QVERIFY(extensionRegistry.removeExtension(liveExtId));
        QTRY_COMPARE_WITH_TIMEOUT(extensionRegistry.pendingEngineOperations(), 0, 5000);

        // Verify profile accent color stripe renders when configured on BrowserSettings.
        browserSettings.setProfileAccentColor(QStringLiteral("#059669"));
        auto *accentStripe = item(restoredWindow->contentItem(), "profileAccentStripe");
        QTRY_VERIFY(accentStripe && accentStripe->isVisible());
        browserSettings.setProfileAccentColor(QString());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

int main(int argc, char **argv) {
    QtWebEngineQuick::initialize();
    qmlRegisterType<Backend>("Waypoint.Native", 1, 0, "CodexBackend");
    QGuiApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    WaypointTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "waypoint_tests.moc"
