#include "browserimport.h"
#include "browsersettings.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>
#include <QtTest>

namespace {
bool writeBytes(const QString &path, const QByteArray &data) {
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(data) == data.size();
}

bool createChromeHistoryDb(const QString &dbPath) {
    const QString connName = QStringLiteral("test-chrome-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(dbPath);
        if (db.open()) {
            QSqlQuery q(db);
            ok = q.exec(QStringLiteral(
                "CREATE TABLE urls ("
                "id INTEGER PRIMARY KEY, "
                "url LONGVARCHAR, "
                "title LONGVARCHAR, "
                "visit_count INTEGER DEFAULT 1, "
                "last_visit_time INTEGER DEFAULT 0)"));
            // 2025-01-15T12:00:00Z in Chrome microseconds: (1736942400 + 11644473600) * 1000000 = 13381416000000000
            if (ok) {
                ok = q.exec(QStringLiteral(
                    "INSERT INTO urls (url, title, visit_count, last_visit_time) VALUES "
                    "('https://example.com/recent', 'Recent Page', 3, 13381416000000000), "
                    "('https://example.com/older', 'Older Page', 1, 13381329600000000), "
                    "('https://example.com/recent', 'Duplicate Recent', 2, 13381300000000000), "
                    "('chrome://settings', 'Chrome Settings', 1, 13381416000000001), "
                    "('file:///etc/passwd', 'Local File', 1, 13381416000000002), "
                    "('javascript:alert(1)', 'XSS', 1, 13381416000000003)"));
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connName);
    return ok;
}

bool createFirefoxPlacesDb(const QString &dbPath) {
    const QString connName = QStringLiteral("test-firefox-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(dbPath);
        if (db.open()) {
            QSqlQuery q(db);
            ok = q.exec(QStringLiteral(
                "CREATE TABLE moz_places ("
                "id INTEGER PRIMARY KEY, "
                "url LONGVARCHAR, "
                "title LONGVARCHAR, "
                "visit_count INTEGER DEFAULT 0, "
                "last_visit_date INTEGER)"))
                && q.exec(QStringLiteral(
                    "CREATE TABLE moz_bookmarks ("
                    "id INTEGER PRIMARY KEY, "
                    "type INTEGER, "
                    "fk INTEGER, "
                    "parent INTEGER, "
                    "title LONGVARCHAR)"));
            if (ok) {
                // 2025-02-01T10:00:00Z = 1738404000000000 us
                ok = q.exec(QStringLiteral(
                    "INSERT INTO moz_places (id, url, title, visit_count, last_visit_date) VALUES "
                    "(1, 'https://mozilla.org/docs', 'Mozilla Docs', 5, 1738404000000000), "
                    "(2, 'https://qt.io/reference', 'Qt Reference', 2, 1738317600000000), "
                    "(3, 'about:config', 'About Config', 1, 1738405000000000), "
                    "(4, 'place:sort=8&maxResults=10', 'Most Visited', 0, NULL), "
                    "(5, 'data:text/html,<h1>hi</h1>', 'Data URL', 1, 1738406000000000), "
                    "(6, 'http://localhost:8080/app', 'Local App', 0, NULL)"));
            }
            if (ok) {
                ok = q.exec(QStringLiteral(
                    "INSERT INTO moz_bookmarks (id, type, fk, parent, title) VALUES "
                    "(1, 2, NULL, 0, 'root'), "
                    "(2, 2, NULL, 1, 'Bookmarks Toolbar'), "
                    "(3, 2, NULL, 2, 'Docs'), "
                    "(4, 1, 1, 3, 'MDN Bookmark'), "
                    "(5, 1, 6, 2, ''), "
                    "(6, 1, 4, 2, 'Smart Folder'), "
                    "(7, 1, 5, 2, 'Bad Data Bookmark')"));
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connName);
    return ok;
}
} // namespace

class SettingsImportTests : public QObject {
    Q_OBJECT

private slots:
    void searchEngineUrlsAndCustomValidation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        BrowserSettings settings(dir.path(), false);
        QCOMPARE(settings.searchEngine(), QStringLiteral("duckduckgo"));
        QCOMPARE(settings.searchEngines().size(), 6);

        const QUrl ddg = settings.searchUrl(QStringLiteral("qt6 & c++"));
        QVERIFY(ddg.isValid());
        QCOMPARE(ddg.host(), QStringLiteral("duckduckgo.com"));
        QCOMPARE(QUrlQuery(ddg).queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded), QStringLiteral("qt6 & c++"));
        QVERIFY(!settings.searchUrl(QStringLiteral("   ")).isValid());

        settings.setSearchEngine(QStringLiteral("kagi"));
        QCOMPARE(settings.searchEngine(), QStringLiteral("kagi"));
        QCOMPARE(settings.searchUrl(QStringLiteral("waypoint")).host(), QStringLiteral("kagi.com"));

        settings.setSearchEngine(QStringLiteral("google"));
        QCOMPARE(settings.searchUrl(QStringLiteral("waypoint")).host(), QStringLiteral("www.google.com"));

        settings.setSearchEngine(QStringLiteral("bing"));
        QCOMPARE(settings.searchUrl(QStringLiteral("waypoint")).host(), QStringLiteral("www.bing.com"));

        settings.setSearchEngine(QStringLiteral("startpage"));
        QCOMPARE(settings.searchUrl(QStringLiteral("waypoint")).host(), QStringLiteral("www.startpage.com"));

        // Unknown engine is ignored.
        settings.setSearchEngine(QStringLiteral("unknown-engine"));
        QCOMPARE(settings.searchEngine(), QStringLiteral("startpage"));

        // Custom search engine validation.
        settings.setSearchEngine(QStringLiteral("custom"));
        QCOMPARE(settings.searchEngine(), QStringLiteral("custom"));
        // Falls back to DuckDuckGo when custom template is not set yet.
        QCOMPARE(settings.searchUrl(QStringLiteral("fallback")).host(), QStringLiteral("duckduckgo.com"));

        settings.setCustomSearchUrl(QStringLiteral("https://search.example.org/no-placeholder"));
        QVERIFY(settings.customSearchUrl().isEmpty());
        QVERIFY(!settings.customSearchUrlError().isEmpty());

        settings.setCustomSearchUrl(QStringLiteral("javascript:alert('%s')"));
        QVERIFY(settings.customSearchUrl().isEmpty());
        QVERIFY(!settings.customSearchUrlError().isEmpty());

        settings.setCustomSearchUrl(QStringLiteral("ftp://search.example.org/?q=%s"));
        QVERIFY(settings.customSearchUrl().isEmpty());
        QVERIFY(!settings.customSearchUrlError().isEmpty());

        settings.setCustomSearchUrl(QStringLiteral("https://search.example.org/find?q=%s&lang=en"));
        QCOMPARE(settings.customSearchUrl(), QStringLiteral("https://search.example.org/find?q=%s&lang=en"));
        QVERIFY(settings.customSearchUrlError().isEmpty());

        const QUrl customUrl = settings.searchUrl(QStringLiteral("hello world"));
        QCOMPARE(customUrl.host(), QStringLiteral("search.example.org"));
        QCOMPARE(QUrlQuery(customUrl).queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded), QStringLiteral("hello world"));
        QCOMPARE(QUrlQuery(customUrl).queryItemValue(QStringLiteral("lang"), QUrl::FullyDecoded), QStringLiteral("en"));
    }

    void startupBehaviorAndHomepageValidation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        BrowserSettings settings(dir.path(), false);
        QCOMPARE(settings.startupBehavior(), QStringLiteral("restore"));
        QVERIFY(settings.homepage().isEmpty());

        settings.setStartupBehavior(QStringLiteral("blank"));
        QCOMPARE(settings.startupBehavior(), QStringLiteral("blank"));

        settings.setStartupBehavior(QStringLiteral("invalid"));
        QCOMPARE(settings.startupBehavior(), QStringLiteral("blank"));

        settings.setStartupBehavior(QStringLiteral("homepage"));
        QCOMPARE(settings.startupBehavior(), QStringLiteral("homepage"));

        settings.setHomepage(QStringLiteral("javascript:alert(1)"));
        QVERIFY(settings.homepage().isEmpty());
        QVERIFY(!settings.homepageError().isEmpty());

        settings.setHomepage(QStringLiteral("file:///etc/hosts"));
        QVERIFY(settings.homepage().isEmpty());
        QVERIFY(!settings.homepageError().isEmpty());

        settings.setHomepage(QStringLiteral("https://news.example.org/home"));
        QCOMPARE(settings.homepage(), QStringLiteral("https://news.example.org/home"));
        QVERIFY(settings.homepageError().isEmpty());

        settings.setHomepage(QString());
        QVERIFY(settings.homepage().isEmpty());
        QVERIFY(settings.homepageError().isEmpty());
    }

    void shortcutsConflictResetPersistenceAndPrivateIsolation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        BrowserSettings settings(dir.path(), false);
        QCOMPARE(settings.shortcutEntries().size(), 14);
        QCOMPARE(settings.shortcut(QStringLiteral("addressBar")), QStringLiteral("Ctrl+L"));
        QCOMPARE(settings.shortcut(QStringLiteral("universalSearch")), QStringLiteral("Ctrl+K"));
        QCOMPARE(settings.shortcut(QStringLiteral("settings")), QStringLiteral("Ctrl+,"));

        // Reject empty, invalid, unknown action, and duplicates.
        QVERIFY(!settings.setShortcut(QStringLiteral("reload"), QString()));
        QVERIFY(!settings.shortcutError().isEmpty());

        QVERIFY(!settings.setShortcut(QStringLiteral("reload"), QStringLiteral("Ctrl+NotARealKey")));
        QVERIFY(!settings.shortcutError().isEmpty());

        QVERIFY(!settings.setShortcut(QStringLiteral("reload"), QStringLiteral("Ctrl+")));
        QVERIFY(!settings.shortcutError().isEmpty());

        QVERIFY(settings.setShortcut(QStringLiteral("reload"), QStringLiteral("+")));
        QCOMPARE(settings.shortcut(QStringLiteral("reload")), QStringLiteral("+"));
        BrowserSettings withPlusShortcut(dir.path(), false);
        QCOMPARE(withPlusShortcut.shortcut(QStringLiteral("reload")), QStringLiteral("+"));

        QVERIFY(!settings.setShortcut(QStringLiteral("nonexistentAction"), QStringLiteral("Ctrl+P")));
        QVERIFY(!settings.shortcutError().isEmpty());

        QVERIFY(!settings.setShortcut(QStringLiteral("newTab"), QStringLiteral("Ctrl+L")));
        QCOMPARE(settings.shortcut(QStringLiteral("newTab")), QStringLiteral("Ctrl+T"));
        QVERIFY(settings.shortcutError().contains(QStringLiteral("Ctrl+L")));

        // Valid updates clear error and persist.
        QVERIFY(settings.setShortcut(QStringLiteral("reload"), QStringLiteral("F5")));
        QCOMPARE(settings.shortcut(QStringLiteral("reload")), QStringLiteral("F5"));
        QVERIFY(settings.shortcutError().isEmpty());

        QVERIFY(settings.setShortcut(QStringLiteral("universalSearch"), QStringLiteral("Ctrl+Shift+P")));
        QCOMPARE(settings.shortcut(QStringLiteral("universalSearch")), QStringLiteral("Ctrl+Shift+P"));

        // Setting an action to its own current shortcut succeeds.
        QVERIFY(settings.setShortcut(QStringLiteral("reload"), QStringLiteral("F5")));

        settings.setSearchEngine(QStringLiteral("kagi"));
        settings.setStartupBehavior(QStringLiteral("homepage"));
        settings.setHomepage(QStringLiteral("https://start.example.org"));

        // Reload in a fresh instance and confirm persistence.
        BrowserSettings reloaded(dir.path(), false);
        QCOMPARE(reloaded.searchEngine(), QStringLiteral("kagi"));
        QCOMPARE(reloaded.startupBehavior(), QStringLiteral("homepage"));
        QCOMPARE(reloaded.homepage(), QStringLiteral("https://start.example.org"));
        QCOMPARE(reloaded.shortcut(QStringLiteral("reload")), QStringLiteral("F5"));
        QCOMPARE(reloaded.shortcut(QStringLiteral("universalSearch")), QStringLiteral("Ctrl+Shift+P"));

        // Private mode reads saved profile defaults but never writes changes to disk.
        BrowserSettings privateSettings(dir.path(), true);
        QVERIFY(privateSettings.privateMode());
        QCOMPARE(privateSettings.searchEngine(), QStringLiteral("kagi"));
        QCOMPARE(privateSettings.shortcut(QStringLiteral("reload")), QStringLiteral("F5"));

        QSignalSpy spy(&privateSettings, &BrowserSettings::changed);
        privateSettings.setSearchEngine(QStringLiteral("bing"));
        QVERIFY(privateSettings.setShortcut(QStringLiteral("reload"), QStringLiteral("Ctrl+Shift+R")));
        QCOMPARE(privateSettings.searchEngine(), QStringLiteral("bing"));
        QCOMPARE(privateSettings.shortcut(QStringLiteral("reload")), QStringLiteral("Ctrl+Shift+R"));
        QVERIFY(spy.size() >= 2);

        BrowserSettings afterPrivate(dir.path(), false);
        QCOMPARE(afterPrivate.searchEngine(), QStringLiteral("kagi"));
        QCOMPARE(afterPrivate.shortcut(QStringLiteral("reload")), QStringLiteral("F5"));

        // Private mode with empty directory creates no settings.ini on disk.
        QTemporaryDir cleanDir;
        QVERIFY(cleanDir.isValid());
        BrowserSettings isolatedPrivate(cleanDir.path(), true);
        isolatedPrivate.setSearchEngine(QStringLiteral("google"));
        QVERIFY(!QFileInfo::exists(QDir(cleanDir.path()).filePath(QStringLiteral("settings.ini"))));

        // Reset shortcuts restores defaults and persists.
        afterPrivate.resetShortcuts();
        QCOMPARE(afterPrivate.shortcut(QStringLiteral("reload")), QStringLiteral("Ctrl+R"));
        QCOMPARE(afterPrivate.shortcut(QStringLiteral("universalSearch")), QStringLiteral("Ctrl+K"));
        BrowserSettings afterReset(dir.path(), false);
        QCOMPARE(afterReset.shortcut(QStringLiteral("reload")), QStringLiteral("Ctrl+R"));
    }

    void searchSettingsIndexAndRanking() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        BrowserSettings settings(dir.path(), true);

        const QVariantList all = settings.searchSettings(QString());
        QCOMPARE(all.size(), 18);

        for (const auto &query : QStringList{"switch provider", "change provider", "switch claude"}) {
            const auto hits = settings.searchSettings(query);
            QVERIFY2(!hits.isEmpty(), qPrintable(query));
            QCOMPARE(hits.first().toMap().value("route").toString(), QString("waypoint://settings/providers"));
        }

        const QVariantList defaultBrowserHits = settings.searchSettings(QStringLiteral("default browser"));
        QVERIFY(!defaultBrowserHits.isEmpty());
        QCOMPARE(defaultBrowserHits.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("default-browser"));

        const QVariantList searchHits = settings.searchSettings(QStringLiteral("search engine"));
        QVERIFY(!searchHits.isEmpty());
        QCOMPARE(searchHits.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("search-engine"));

        const QVariantList shortcutHits = settings.searchSettings(QStringLiteral("shortcut"));
        QVERIFY(!shortcutHits.isEmpty());
        QCOMPARE(shortcutHits.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("shortcuts"));

        const QVariantList importHits = settings.searchSettings(QStringLiteral("firefox"));
        QVERIFY(!importHits.isEmpty());
        QCOMPARE(importHits.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("browser-import"));
        QCOMPARE(importHits.first().toMap().value(QStringLiteral("route")).toString(), QStringLiteral("waypoint://settings/import"));

        const QVariantList privacyHits = settings.searchSettings(QStringLiteral("tracker"));
        QVERIFY(!privacyHits.isEmpty());
        QCOMPARE(privacyHits.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("privacy"));

        for (const QString &provider : QStringList{"codex", "claude", "gemini", "antigravity", "agy"}) {
            const QVariantList usageHits = settings.searchSettings(provider + QStringLiteral(" token"));
            QVERIFY2(!usageHits.isEmpty(), qPrintable(provider));
            QCOMPARE(usageHits.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("usage"));
            QCOMPARE(usageHits.first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Token usage"));
        }

        QVERIFY(settings.searchSettings(QStringLiteral("zzzz-no-match-999")).isEmpty());
    }

#ifdef Q_OS_MACOS
    void macPreviewDoesNotOfferDefaultBrowserRegistration() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        BrowserSettings settings(directory.path(), false);
        const auto status = settings.defaultBrowserStatus();
        QVERIFY(!status.value("supported").toBool());
        const QString guidance = status.value("error").toString();
        QVERIFY(!guidance.isEmpty());
        QVERIFY(guidance.contains(QStringLiteral("System Settings")));
        QVERIFY(guidance.contains(QStringLiteral("Desktop & Dock")));
        QVERIFY(guidance.contains(QStringLiteral("Default web browser")));
        QVERIFY(!settings.setAsDefaultBrowser().value("ok").toBool());
    }
#else
    void defaultBrowserRegistrationUsesXdgSettingsAndDesktopEntryHandlesHttp() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString binDir = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(binDir));
        const QString stateFile = dir.filePath(QStringLiteral("default-browser.txt"));
        {
            QFile sf(stateFile);
            QVERIFY(sf.open(QIODevice::WriteOnly | QIODevice::Truncate));
            sf.write("firefox.desktop\n");
        }
        const QString fakeXdg = binDir + QStringLiteral("/xdg-settings");
        {
            QFile script(fakeXdg);
            QVERIFY(script.open(QIODevice::WriteOnly | QIODevice::Truncate));
            script.write(
                "#!/bin/sh\n"
                "STATE=\"$WAYPOINT_TEST_DEFAULT_BROWSER_FILE\"\n"
                "if [ \"$1\" = \"get\" ] && [ \"$2\" = \"default-web-browser\" ]; then\n"
                "  cat \"$STATE\"\n"
                "  exit 0\n"
                "fi\n"
                "if [ \"$1\" = \"set\" ] && [ \"$2\" = \"default-web-browser\" ]; then\n"
                "  printf '%s\\n' \"$3\" > \"$STATE\"\n"
                "  exit 0\n"
                "fi\n"
                "exit 1\n");
            QVERIFY(QFile::setPermissions(fakeXdg,
                QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                | QFileDevice::ReadGroup | QFileDevice::ExeGroup));
        }

        const QByteArray oldPath = qgetenv("PATH");
        const QByteArray oldState = qgetenv("WAYPOINT_TEST_DEFAULT_BROWSER_FILE");
        qputenv("PATH", binDir.toUtf8() + ":" + oldPath);
        qputenv("WAYPOINT_TEST_DEFAULT_BROWSER_FILE", stateFile.toUtf8());
        const auto restoreEnv = qScopeGuard([oldPath, oldState]() {
            qputenv("PATH", oldPath);
            if (oldState.isEmpty())
                qunsetenv("WAYPOINT_TEST_DEFAULT_BROWSER_FILE");
            else
                qputenv("WAYPOINT_TEST_DEFAULT_BROWSER_FILE", oldState);
        });

        BrowserSettings regular(dir.path(), false);
        const QVariantMap before = regular.defaultBrowserStatus();
        QCOMPARE(before.value(QStringLiteral("supported")).toBool(), true);
        QCOMPARE(before.value(QStringLiteral("isDefault")).toBool(), false);
        QCOMPARE(before.value(QStringLiteral("current")).toString(), QStringLiteral("firefox.desktop"));

        // Private sessions cannot modify system default browser.
        BrowserSettings priv(dir.path(), true);
        QCOMPARE(priv.setAsDefaultBrowser().value(QStringLiteral("ok")).toBool(), false);

        const QVariantMap after = regular.setAsDefaultBrowser();
        QCOMPARE(after.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(after.value(QStringLiteral("isDefault")).toBool(), true);
        QCOMPARE(regular.defaultBrowserStatus().value(QStringLiteral("isDefault")).toBool(), true);

        // Verify waypoint.desktop declares %u and HTTP/HTTPS MIME handlers.
        QFile desktop(QStringLiteral(QT_TESTCASE_SOURCEDIR) + QStringLiteral("/share/waypoint.desktop"));
        QVERIFY(desktop.open(QIODevice::ReadOnly));
        const QString desktopText = QString::fromUtf8(desktop.readAll());
        QVERIFY(desktopText.contains(QStringLiteral("Exec=waypoint %u")));
        QVERIFY(desktopText.contains(QStringLiteral("x-scheme-handler/http")));
        QVERIFY(desktopText.contains(QStringLiteral("x-scheme-handler/https")));
    }

#endif

    void importChromiumBookmarksJson() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QByteArray json =
            "{"
            "\"version\": 1,"
            "\"roots\": {"
            "  \"bookmark_bar\": {"
            "    \"type\": \"folder\","
            "    \"name\": \"Bookmarks Bar\","
            "    \"children\": ["
            "      { \"type\": \"url\", \"name\": \"Example\", \"url\": \"https://example.com/home\" },"
            "      { \"type\": \"url\", \"name\": \"Duplicate\", \"url\": \"https://example.com/home\" },"
            "      { \"type\": \"url\", \"name\": \"Unsafe JS\", \"url\": \"javascript:alert(1)\" },"
            "      { \"type\": \"url\", \"name\": \"Unsafe File\", \"url\": \"file:///etc/passwd\" },"
            "      { \"type\": \"url\", \"name\": \"Unsafe Creds\", \"url\": \"https://user:pass@example.com/secret\" },"
            "      {"
            "        \"type\": \"folder\","
            "        \"name\": \"Dev\","
            "        \"children\": ["
            "          { \"type\": \"url\", \"name\": \"Qt Docs\", \"url\": \"https://doc.qt.io/qt-6/\" }"
            "        ]"
            "      }"
            "    ]"
            "  }"
            "}"
            "}";

        const QString filePath = dir.filePath(QStringLiteral("Bookmarks"));
        QVERIFY(writeBytes(filePath, json));

        BrowserImport importer;
        const QVariantMap preview = importer.previewImport(filePath);
        QVERIFY(preview.value(QStringLiteral("ok")).toBool());
        QCOMPARE(preview.value(QStringLiteral("sourceType")).toString(), QStringLiteral("chromium-bookmarks"));
        QCOMPARE(preview.value(QStringLiteral("bookmarkCount")).toInt(), 2);
        QCOMPARE(preview.value(QStringLiteral("historyCount")).toInt(), 0);
        QVERIFY(!preview.value(QStringLiteral("warnings")).toStringList().isEmpty());

        const QVariantMap parsed = importer.parseImport(filePath);
        QVERIFY(parsed.value(QStringLiteral("ok")).toBool());
        const QVariantList bookmarks = parsed.value(QStringLiteral("bookmarks")).toList();
        QCOMPARE(bookmarks.size(), 2);
        QCOMPARE(bookmarks.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.com/home"));
        QCOMPARE(bookmarks.at(0).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("Bookmarks Bar"));
        QCOMPARE(bookmarks.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://doc.qt.io/qt-6/"));
        QCOMPARE(bookmarks.at(1).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("Bookmarks Bar / Dev"));
    }

    void importNetscapeBookmarksHtml() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QByteArray html =
            "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
            "<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
            "<TITLE>Bookmarks</TITLE>\n"
            "<H1>Bookmarks</H1>\n"
            "<DL><p>\n"
            "    <DT><H3>Reading</H3>\n"
            "    <DL><p>\n"
            "        <DT><A HREF=\"https://example.org/a?x=1&amp;y=2\">News &amp; Notes</A>\n"
            "        <DT><H3>Tech</H3>\n"
            "        <DL><p>\n"
            "            <DT><A HREF=\"https://kernel.org\">Linux &#39;Kernel&#39;</A>\n"
            "        </DL><p>\n"
            "    </DL><p>\n"
            "    <DT><A HREF=\"javascript:void(0)\">Bookmarklet</A>\n"
            "    <DT><A HREF=\"about:blank\">Blank</A>\n"
            "    <DT><A HREF=\"data:text/plain,hello\">Data</A>\n"
            "</DL><p>";

        const QString filePath = dir.filePath(QStringLiteral("bookmarks.html"));
        QVERIFY(writeBytes(filePath, html));

        BrowserImport importer;
        const QVariantMap parsed = importer.parseImport(filePath);
        QVERIFY(parsed.value(QStringLiteral("ok")).toBool());
        QCOMPARE(parsed.value(QStringLiteral("sourceType")).toString(), QStringLiteral("netscape-html"));

        const QVariantList bookmarks = parsed.value(QStringLiteral("bookmarks")).toList();
        QCOMPARE(bookmarks.size(), 2);
        QCOMPARE(bookmarks.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.org/a?x=1&y=2"));
        QCOMPARE(bookmarks.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("News & Notes"));
        QCOMPARE(bookmarks.at(0).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("Reading"));
        QCOMPARE(bookmarks.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://kernel.org"));
        QCOMPARE(bookmarks.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Linux 'Kernel'"));
        QCOMPARE(bookmarks.at(1).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("Reading / Tech"));
    }

    void importFirefoxJsonBackupAndGenericHistoryJson() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QByteArray firefoxJson =
            "{"
            "\"title\": \"\","
            "\"typeCode\": 2,"
            "\"root\": \"placesRoot\","
            "\"children\": ["
            "  {"
            "    \"title\": \"Bookmarks Menu\","
            "    \"typeCode\": 2,"
            "    \"children\": ["
            "      { \"title\": \"Rust\", \"typeCode\": 1, \"uri\": \"https://www.rust-lang.org/\" },"
            "      { \"title\": \"Smart Query\", \"typeCode\": 1, \"uri\": \"place:type=6&sort=14\" },"
            "      { \"title\": \"Chrome Internal\", \"typeCode\": 1, \"uri\": \"chrome://extensions\" }"
            "    ]"
            "  }"
            "]"
            "}";

        const QString ffPath = dir.filePath(QStringLiteral("bookmarks-2025.json"));
        QVERIFY(writeBytes(ffPath, firefoxJson));

        BrowserImport importer;
        const QVariantMap ffParsed = importer.parseImport(ffPath);
        QVERIFY(ffParsed.value(QStringLiteral("ok")).toBool());
        QCOMPARE(ffParsed.value(QStringLiteral("sourceType")).toString(), QStringLiteral("firefox-bookmarks"));
        const QVariantList ffBookmarks = ffParsed.value(QStringLiteral("bookmarks")).toList();
        QCOMPARE(ffBookmarks.size(), 1);
        QCOMPARE(ffBookmarks.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://www.rust-lang.org/"));
        QCOMPARE(ffBookmarks.at(0).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("Bookmarks Menu"));

        const QByteArray historyJson =
            "["
            "  { \"url\": \"https://example.com/1\", \"title\": \"One\", \"visitedAt\": \"2025-03-01T08:30:00Z\" },"
            "  { \"url\": \"https://example.com/1\", \"title\": \"One Dup\", \"visitedAt\": \"2025-03-01T08:00:00Z\" },"
            "  { \"url\": \"http://example.com/2\", \"title\": \"Two\", \"lastVisitTime\": 1738404000000 },"
            "  { \"url\": \"file:///home/user/secret.txt\", \"title\": \"Secret\", \"visitedAt\": \"2025-03-01T09:00:00Z\" }"
            "]";

        const QString histPath = dir.filePath(QStringLiteral("history.json"));
        QVERIFY(writeBytes(histPath, historyJson));

        const QVariantMap histParsed = importer.parseImport(histPath);
        QVERIFY(histParsed.value(QStringLiteral("ok")).toBool());
        QCOMPARE(histParsed.value(QStringLiteral("sourceType")).toString(), QStringLiteral("json-history"));
        const QVariantList history = histParsed.value(QStringLiteral("history")).toList();
        QCOMPARE(history.size(), 2);
        QCOMPARE(history.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.com/1"));
        QCOMPARE(history.at(0).toMap().value(QStringLiteral("visitedAt")).toString(), QStringLiteral("2025-03-01T08:30:00Z"));
        QCOMPARE(history.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("http://example.com/2"));
        QVERIFY(!history.at(1).toMap().value(QStringLiteral("visitedAt")).toString().isEmpty());
    }

    void importSyntheticChromeAndFirefoxSqliteAndProfileDirs() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 1. Chrome profile directory with both Bookmarks JSON and History SQLite.
        const QString chromeProfile = dir.filePath(QStringLiteral("chrome-profile"));
        QVERIFY(QDir().mkpath(chromeProfile));
        QVERIFY(writeBytes(QDir(chromeProfile).filePath(QStringLiteral("Bookmarks")),
            "{\"roots\":{\"bookmark_bar\":{\"type\":\"folder\",\"name\":\"Bar\","
            "\"children\":[{\"type\":\"url\",\"name\":\"Way\",\"url\":\"https://waypoint.example/\"}]}}}"));
        const QString chromeHistoryPath = QDir(chromeProfile).filePath(QStringLiteral("History"));
        QVERIFY(createChromeHistoryDb(chromeHistoryPath));

        BrowserImport importer;
        const QVariantMap directChrome = importer.parseImport(chromeHistoryPath);
        QVERIFY(directChrome.value(QStringLiteral("ok")).toBool());
        QCOMPARE(directChrome.value(QStringLiteral("sourceType")).toString(), QStringLiteral("chromium-history"));
        const QVariantList chromeHistory = directChrome.value(QStringLiteral("history")).toList();
        QCOMPARE(chromeHistory.size(), 2);
        QCOMPARE(chromeHistory.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.com/recent"));
        QCOMPARE(chromeHistory.at(0).toMap().value(QStringLiteral("visitedAt")).toString(), QStringLiteral("2025-01-15T12:00:00Z"));
        QCOMPARE(chromeHistory.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.com/older"));

        const QVariantMap fullChromeProfile = importer.parseImport(chromeProfile);
        QVERIFY(fullChromeProfile.value(QStringLiteral("ok")).toBool());
        QCOMPARE(fullChromeProfile.value(QStringLiteral("sourceType")).toString(), QStringLiteral("chromium-profile"));
        QCOMPARE(fullChromeProfile.value(QStringLiteral("bookmarks")).toList().size(), 1);
        QCOMPARE(fullChromeProfile.value(QStringLiteral("history")).toList().size(), 2);

        // 2. Firefox profile directory with places.sqlite.
        const QString firefoxProfile = dir.filePath(QStringLiteral("ff-profile"));
        QVERIFY(QDir().mkpath(firefoxProfile));
        const QString placesPath = QDir(firefoxProfile).filePath(QStringLiteral("places.sqlite"));
        QVERIFY(createFirefoxPlacesDb(placesPath));

        const QVariantMap directPlaces = importer.parseImport(placesPath);
        QVERIFY(directPlaces.value(QStringLiteral("ok")).toBool());
        QCOMPARE(directPlaces.value(QStringLiteral("sourceType")).toString(), QStringLiteral("firefox-sqlite"));

        const QVariantMap ffProfileResult = importer.parseImport(firefoxProfile);
        QVERIFY(ffProfileResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(ffProfileResult.value(QStringLiteral("sourceType")).toString(), QStringLiteral("firefox-profile"));

        const QVariantList ffBookmarks = ffProfileResult.value(QStringLiteral("bookmarks")).toList();
        QCOMPARE(ffBookmarks.size(), 2);
        QCOMPARE(ffBookmarks.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://mozilla.org/docs"));
        QCOMPARE(ffBookmarks.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("MDN Bookmark"));
        QCOMPARE(ffBookmarks.at(0).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("Bookmarks Toolbar / Docs"));
        QCOMPARE(ffBookmarks.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("http://localhost:8080/app"));
        QCOMPARE(ffBookmarks.at(1).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("Bookmarks Toolbar"));

        const QVariantList ffHistory = ffProfileResult.value(QStringLiteral("history")).toList();
        QCOMPARE(ffHistory.size(), 2);
        QCOMPARE(ffHistory.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://mozilla.org/docs"));
        QCOMPARE(ffHistory.at(0).toMap().value(QStringLiteral("visitedAt")).toString(), QStringLiteral("2025-02-01T10:00:00Z"));
        QCOMPARE(ffHistory.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://qt.io/reference"));
    }

    void detectSourcesAndErrorHandling() {
        QTemporaryDir fakeHome;
        QVERIFY(fakeHome.isValid());

        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral(".config/google-chrome/Default/Bookmarks")), "{}"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral(".config/google-chrome/Default/Preferences")),
            "{\"profile\":{\"name\":\"Personal\"}}"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral(".config/chromium/Profile 1/History")), "stub"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral(".config/BraveSoftware/Brave-Browser/Default/Bookmarks")), "{}"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral(".config/vivaldi/Default/Bookmarks")), "{}"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral(".config/microsoft-edge/Default/History")), "stub"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral(".mozilla/firefox/xyz987.default-release/places.sqlite")), "stub"));

        BrowserImport importer;
        const QVariantList sources = importer.detectSources(fakeHome.path());
        QCOMPARE(sources.size(), 6);

        QSet<QString> browsers;
        bool sawChromePersonal = false;
        bool sawFirefoxRelease = false;
        for (const QVariant &entry : sources) {
            const QVariantMap map = entry.toMap();
            browsers.insert(map.value(QStringLiteral("browser")).toString());
            if (map.value(QStringLiteral("browser")).toString() == QStringLiteral("Google Chrome")
                && map.value(QStringLiteral("profile")).toString() == QStringLiteral("Personal")) {
                sawChromePersonal = true;
            }
            if (map.value(QStringLiteral("browser")).toString() == QStringLiteral("Firefox")
                && map.value(QStringLiteral("profile")).toString() == QStringLiteral("default-release")
                && map.value(QStringLiteral("sourceType")).toString() == QStringLiteral("firefox-profile")) {
                sawFirefoxRelease = true;
            }
        }
        QVERIFY(browsers.contains(QStringLiteral("Google Chrome")));
        QVERIFY(browsers.contains(QStringLiteral("Chromium")));
        QVERIFY(browsers.contains(QStringLiteral("Brave")));
        QVERIFY(browsers.contains(QStringLiteral("Vivaldi")));
        QVERIFY(browsers.contains(QStringLiteral("Microsoft Edge")));
        QVERIFY(browsers.contains(QStringLiteral("Firefox")));
        QVERIFY(sawChromePersonal);
        QVERIFY(sawFirefoxRelease);

        // Non-existent path and invalid JSON errors.
        const QVariantMap missing = importer.previewImport(fakeHome.filePath(QStringLiteral("does-not-exist")));
        QVERIFY(!missing.value(QStringLiteral("ok")).toBool());
        QVERIFY(!missing.value(QStringLiteral("error")).toString().isEmpty());

        const QString badJsonPath = fakeHome.filePath(QStringLiteral("broken.json"));
        QVERIFY(writeBytes(badJsonPath, "{not valid json"));
        const QVariantMap badJson = importer.parseImport(badJsonPath);
        QVERIFY(!badJson.value(QStringLiteral("ok")).toBool());
        QVERIFY(!badJson.value(QStringLiteral("error")).toString().isEmpty());
    }

    void detectMacOsSourcesAndImportSafariHtml() {
        QTemporaryDir fakeHome;
        QVERIFY(fakeHome.isValid());

        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral("Library/Application Support/Google/Chrome/Default/Bookmarks")), "{}"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral("Library/Application Support/Google/Chrome/Default/Preferences")),
            "{\"profile\":{\"name\":\"Work\"}}"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral("Library/Application Support/Chromium/Profile 2/History")), "stub"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral("Library/Application Support/BraveSoftware/Brave-Browser/Default/Bookmarks")), "{}"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral("Library/Application Support/Vivaldi/Default/Bookmarks")), "{}"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral("Library/Application Support/Microsoft Edge/Default/History")), "stub"));
        QVERIFY(writeBytes(fakeHome.filePath(QStringLiteral("Library/Application Support/Firefox/Profiles/abc123.default-release/places.sqlite")), "stub"));

        BrowserImport importer;
        const QVariantList sources = importer.detectSources(fakeHome.path());
        QCOMPARE(sources.size(), 6);

        QSet<QString> browsers;
        bool sawChromeWork = false;
        bool sawFirefoxRelease = false;
        for (const QVariant &entry : sources) {
            const QVariantMap map = entry.toMap();
            browsers.insert(map.value(QStringLiteral("browser")).toString());
            if (map.value(QStringLiteral("browser")).toString() == QStringLiteral("Google Chrome")
                && map.value(QStringLiteral("profile")).toString() == QStringLiteral("Work")) {
                sawChromeWork = true;
            }
            if (map.value(QStringLiteral("browser")).toString() == QStringLiteral("Firefox")
                && map.value(QStringLiteral("profile")).toString() == QStringLiteral("default-release")
                && map.value(QStringLiteral("sourceType")).toString() == QStringLiteral("firefox-profile")) {
                sawFirefoxRelease = true;
            }
        }
        QVERIFY(browsers.contains(QStringLiteral("Google Chrome")));
        QVERIFY(browsers.contains(QStringLiteral("Chromium")));
        QVERIFY(browsers.contains(QStringLiteral("Brave")));
        QVERIFY(browsers.contains(QStringLiteral("Vivaldi")));
        QVERIFY(browsers.contains(QStringLiteral("Microsoft Edge")));
        QVERIFY(browsers.contains(QStringLiteral("Firefox")));
        QVERIFY(sawChromeWork);
        QVERIFY(sawFirefoxRelease);

        // Safari exported bookmarks HTML (includes <HTML> header and <DT><H3 FOLDED> folders).
        const QByteArray safariHtml =
            "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
            "<HTML>\n"
            "<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
            "<Title>Bookmarks</Title>\n"
            "<H1>Bookmarks</H1>\n"
            "<DT><H3 FOLDED>BookmarksBar</H3>\n"
            "<DL><p>\n"
            "    <DT><A HREF=\"https://www.apple.com/\">Apple</A>\n"
            "    <DT><H3 FOLDED>Reading</H3>\n"
            "    <DL><p>\n"
            "        <DT><A HREF=\"https://webkit.org/blog/\">WebKit &amp; Safari</A>\n"
            "    </DL><p>\n"
            "</DL><p>\n"
            "<DT><H3 FOLDED>BookmarksMenu</H3>\n"
            "<DL><p>\n"
            "    <DT><A HREF=\"https://developer.apple.com/\">Apple Developer</A>\n"
            "    <DT><A HREF=\"javascript:alert(1)\">Unsafe</A>\n"
            "</DL><p>\n"
            "</HTML>\n";

        const QString safariPath = fakeHome.filePath(QStringLiteral("Safari Bookmarks.html"));
        QVERIFY(writeBytes(safariPath, safariHtml));

        const QVariantMap parsed = importer.parseImport(safariPath);
        QVERIFY(parsed.value(QStringLiteral("ok")).toBool());
        QCOMPARE(parsed.value(QStringLiteral("sourceType")).toString(), QStringLiteral("netscape-html"));

        const QVariantList bookmarks = parsed.value(QStringLiteral("bookmarks")).toList();
        QCOMPARE(bookmarks.size(), 3);
        QCOMPARE(bookmarks.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://www.apple.com/"));
        QCOMPARE(bookmarks.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Apple"));
        QCOMPARE(bookmarks.at(0).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("BookmarksBar"));
        QCOMPARE(bookmarks.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://webkit.org/blog/"));
        QCOMPARE(bookmarks.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("WebKit & Safari"));
        QCOMPARE(bookmarks.at(1).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("BookmarksBar / Reading"));
        QCOMPARE(bookmarks.at(2).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://developer.apple.com/"));
        QCOMPARE(bookmarks.at(2).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Apple Developer"));
        QCOMPARE(bookmarks.at(2).toMap().value(QStringLiteral("folder")).toString(), QStringLiteral("BookmarksMenu"));
    }

    void importLiveWalSnapshotAndFailOnUnreadableSidecar() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString chromeProfile = dir.filePath(QStringLiteral("live-chrome"));
        QVERIFY(QDir().mkpath(chromeProfile));
        QVERIFY(writeBytes(QDir(chromeProfile).filePath(QStringLiteral("Bookmarks")),
            "{\"roots\":{\"bookmark_bar\":{\"type\":\"folder\",\"name\":\"Bar\","
            "\"children\":[{\"type\":\"url\",\"name\":\"Way\",\"url\":\"https://waypoint.example/\"}]}}}"));

        const QString historyPath = QDir(chromeProfile).filePath(QStringLiteral("History"));
        const QString walPath = historyPath + QStringLiteral("-wal");
        const QString writerConn = QStringLiteral("test-live-wal-") + QUuid::createUuid().toString(QUuid::WithoutBraces);

        {
            QSqlDatabase writer = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), writerConn);
            writer.setDatabaseName(historyPath);
            QVERIFY(writer.open());

            QSqlQuery q(writer);
            QVERIFY(q.exec(QStringLiteral("PRAGMA journal_mode=WAL")));
            QVERIFY(q.exec(QStringLiteral("PRAGMA wal_autocheckpoint=0")));
            QVERIFY(q.exec(QStringLiteral(
                "CREATE TABLE urls ("
                "id INTEGER PRIMARY KEY, "
                "url LONGVARCHAR, "
                "title LONGVARCHAR, "
                "visit_count INTEGER DEFAULT 1, "
                "last_visit_time INTEGER DEFAULT 0)")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO urls (url, title, visit_count, last_visit_time) VALUES "
                "('https://checkpointed.example/one', 'Checkpointed', 1, 13381329600000000)")));
            QVERIFY(q.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)")));

            // Insert a row that stays strictly inside History-wal while writer stays open.
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO urls (url, title, visit_count, last_visit_time) VALUES "
                "('https://wal-only.example/live', 'Live WAL Entry', 2, 13381416000000000)")));
            QVERIFY(QFileInfo::exists(walPath));
            QVERIFY(QFileInfo(walPath).size() > 0);

            // 1. Live WAL snapshot captures both checkpointed and uncheckpointed WAL rows coherently.
            BrowserImport importer;
            const QVariantMap liveResult = importer.parseImport(historyPath);
            QVERIFY2(liveResult.value(QStringLiteral("ok")).toBool(),
                     qPrintable(liveResult.value(QStringLiteral("error")).toString()));
            const QVariantList liveHistory = liveResult.value(QStringLiteral("history")).toList();
            QCOMPARE(liveHistory.size(), 2);
            QCOMPARE(liveHistory.at(0).toMap().value(QStringLiteral("url")).toString(),
                     QStringLiteral("https://wal-only.example/live"));
            QCOMPARE(liveHistory.at(1).toMap().value(QStringLiteral("url")).toString(),
                     QStringLiteral("https://checkpointed.example/one"));

            // 2. Unreadable -wal sidecar fails clearly instead of being silently ignored.
            const QFileDevice::Permissions origPerms = QFile::permissions(walPath);
            QVERIFY(QFile::setPermissions(walPath, QFileDevice::Permissions{}));
            const auto restoreWalPerms = qScopeGuard([&walPath, origPerms]() {
                QFile::setPermissions(walPath, origPerms | QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            });
            QVERIFY(!QFileInfo(walPath).isReadable());

            const QVariantMap unreadableDirect = importer.parseImport(historyPath);
            QVERIFY(!unreadableDirect.value(QStringLiteral("ok")).toBool());
            QVERIFY(!unreadableDirect.value(QStringLiteral("error")).toString().isEmpty());

            // Importing the Chromium profile folder still imports Bookmarks but surfaces a clear warning for History.
            const QVariantMap unreadableProfile = importer.parseImport(chromeProfile);
            QVERIFY(unreadableProfile.value(QStringLiteral("ok")).toBool());
            QCOMPARE(unreadableProfile.value(QStringLiteral("bookmarks")).toList().size(), 1);
            QVERIFY(unreadableProfile.value(QStringLiteral("history")).toList().isEmpty());
            QVERIFY(!unreadableProfile.value(QStringLiteral("warnings")).toStringList().isEmpty());

            writer.close();
        }
        QSqlDatabase::removeDatabase(writerConn);

        // 3. Corrupted SQLite file is rejected clearly by snapshot/quick_check.
        const QString corruptPath = dir.filePath(QStringLiteral("CorruptHistory"));
        QByteArray corruptBytes("SQLite format 3\0", 16);
        corruptBytes.append(QByteArray(4096, '\xFF'));
        QVERIFY(writeBytes(corruptPath, corruptBytes));
        BrowserImport importer;
        const QVariantMap corruptResult = importer.parseImport(corruptPath);
        QVERIFY(!corruptResult.value(QStringLiteral("ok")).toBool());
        QVERIFY(!corruptResult.value(QStringLiteral("error")).toString().isEmpty());
    }

    void importTabListFormatsValidationDedupCapAndErrors() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        BrowserImport importer;

        // 1. Plain-text / OneTab export with invalid schemes, comments, and duplicates.
        const QString oneTabPath = dir.filePath(QStringLiteral("onetab.txt"));
        QVERIFY(writeBytes(oneTabPath,
            "# OneTab export\n"
            "https://example.com/one | First Page\n"
            "https://example.com/two\n"
            "https://example.com/one | Duplicate First\n"
            "javascript:alert(1) | XSS\n"
            "file:///etc/passwd | Local File\n"
            "chrome://settings | Chrome\n"
            "data:text/html,hi | Data\n"
            "   \n"));

        const QVariantMap oneTabPreview = importer.previewTabList(oneTabPath);
        QVERIFY(oneTabPreview.value(QStringLiteral("ok")).toBool());
        QCOMPARE(oneTabPreview.value(QStringLiteral("sourceType")).toString(), QStringLiteral("onetab-text"));
        QCOMPARE(oneTabPreview.value(QStringLiteral("tabCount")).toInt(), 2);
        QCOMPARE(oneTabPreview.value(QStringLiteral("skippedCount")).toInt(), 4);

        const QVariantMap oneTabResult = importer.importTabList(oneTabPath);
        QVERIFY(oneTabResult.value(QStringLiteral("ok")).toBool());
        const QVariantList oneTabTabs = oneTabResult.value(QStringLiteral("tabs")).toList();
        QCOMPARE(oneTabTabs.size(), 2);
        QCOMPARE(oneTabTabs.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.com/one"));
        QCOMPARE(oneTabTabs.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("First Page"));
        QCOMPARE(oneTabTabs.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.com/two"));
        QCOMPARE(oneTabTabs.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("example.com"));

        // 2. Firefox session JSON (windows[].tabs[].entries[-1]).
        const QString ffSessionPath = dir.filePath(QStringLiteral("session.json"));
        QVERIFY(writeBytes(ffSessionPath,
            "{\"windows\":[{\"tabs\":["
            "{\"entries\":[{\"url\":\"https://old.example/\",\"title\":\"Old\"},{\"url\":\"https://mozilla.org/en-US/\",\"title\":\"Mozilla\"}]},"
            "{\"entries\":[{\"url\":\"about:preferences\",\"title\":\"Settings\"}]},"
            "{\"entries\":[{\"url\":\"https://qt.io/\",\"title\":\"Qt\"}]}"
            "]}]}"));
        const QVariantMap ffResult = importer.importTabList(ffSessionPath);
        QVERIFY(ffResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(ffResult.value(QStringLiteral("sourceType")).toString(), QStringLiteral("firefox-session"));
        QCOMPARE(ffResult.value(QStringLiteral("skippedCount")).toInt(), 1);
        const QVariantList ffTabs = ffResult.value(QStringLiteral("tabs")).toList();
        QCOMPARE(ffTabs.size(), 2);
        QCOMPARE(ffTabs.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://mozilla.org/en-US/"));
        QCOMPARE(ffTabs.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Mozilla"));
        QCOMPARE(ffTabs.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://qt.io/"));

        // 3. Generic JSON tab arrays (both top-level array and {tabs: [...]}), plus cap at 100.
        const QString genericObjPath = dir.filePath(QStringLiteral("tabs-obj.json"));
        QVERIFY(writeBytes(genericObjPath,
            "{\"tabs\":[{\"url\":\"https://a.example/\",\"title\":\"A\"},{\"url\":\"javascript:void(0)\",\"title\":\"Bad\"}]}"));
        const QVariantMap genericObj = importer.importTabList(genericObjPath);
        QVERIFY(genericObj.value(QStringLiteral("ok")).toBool());
        QCOMPARE(genericObj.value(QStringLiteral("sourceType")).toString(), QStringLiteral("json-tabs"));
        QCOMPARE(genericObj.value(QStringLiteral("tabs")).toList().size(), 1);
        QCOMPARE(genericObj.value(QStringLiteral("skippedCount")).toInt(), 1);

        QJsonArray manyTabs;
        for (int i = 0; i < 110; ++i) {
            QJsonObject t;
            t.insert(QStringLiteral("url"), QStringLiteral("https://example.org/page/%1").arg(i));
            t.insert(QStringLiteral("title"), QStringLiteral("Page %1").arg(i));
            manyTabs.append(t);
        }
        const QString genericArrPath = dir.filePath(QStringLiteral("tabs-arr.json"));
        QVERIFY(writeBytes(genericArrPath, QJsonDocument(manyTabs).toJson(QJsonDocument::Compact)));
        const QVariantMap capped = importer.importTabList(genericArrPath);
        QVERIFY(capped.value(QStringLiteral("ok")).toBool());
        QCOMPARE(capped.value(QStringLiteral("tabs")).toList().size(), 100);
        QCOMPARE(capped.value(QStringLiteral("skippedCount")).toInt(), 10);

        // 4. Netscape / Safari HTML reading list.
        const QString htmlPath = dir.filePath(QStringLiteral("reading-list.html"));
        QVERIFY(writeBytes(htmlPath,
            "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
            "<DL><p>\n"
            "  <DT><A HREF=\"https://webkit.org/\">WebKit</A>\n"
            "  <DT><A HREF=\"file:///tmp/secret.txt\">Secret</A>\n"
            "</DL><p>\n"));
        const QVariantMap htmlResult = importer.importTabList(htmlPath);
        QVERIFY(htmlResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(htmlResult.value(QStringLiteral("sourceType")).toString(), QStringLiteral("netscape-html"));
        QCOMPARE(htmlResult.value(QStringLiteral("tabs")).toList().size(), 1);
        QCOMPARE(htmlResult.value(QStringLiteral("skippedCount")).toInt(), 1);

        // 5. Missing and malformed files.
        const QVariantMap missing = importer.importTabList(dir.filePath(QStringLiteral("nope.txt")));
        QVERIFY(!missing.value(QStringLiteral("ok")).toBool());
        QVERIFY(!missing.value(QStringLiteral("error")).toString().isEmpty());

        const QString malformedJson = dir.filePath(QStringLiteral("malformed.json"));
        QVERIFY(writeBytes(malformedJson, "{not valid json"));
        const QVariantMap badJson = importer.importTabList(malformedJson);
        QVERIFY(!badJson.value(QStringLiteral("ok")).toBool());
        QVERIFY(!badJson.value(QStringLiteral("error")).toString().isEmpty());
    }
};

QTEST_GUILESS_MAIN(SettingsImportTests)
#include "settings_import_tests.moc"
