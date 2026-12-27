#include "browsersettings.h"
#include "chathistory.h"
#include "companionextras.h"
#include "contentblocker.h"
#include "meetings.h"
#include "modelprefs.h"
#include "routinescheduler.h"
#include "sitedatamanager.h"
#include "workspace.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

namespace {

bool writeFile(const QString &path, const QByteArray &content) {
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(content) == content.size();
}

QString readText(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readAll());
}

} // namespace

class PrivacyBlockerTests : public QObject {
    Q_OBJECT

private slots:
    void siteStorageSelectiveReset() {
        QTemporaryDir root;
        const QString profile = root.filePath("profile");
        const QString engine = profile + "/webengine";
        const QStringList dirs{"Local Storage", "IndexedDB", "Service Worker", "Session Storage"};
        for (const auto &name : dirs)
            QVERIFY(writeFile(engine + "/" + name + "/nested/data", "data"));
        const QStringList keep{"settings.ini", "bookmarks.ini", "workspace.ini", "chats.ini", "webengine/Cookies"};
        for (const auto &name : keep)
            QVERIFY(writeFile(profile + "/" + name, "keep"));
        SiteDataManager manager(profile);
        int clears = 0;
        manager.registerResetHandler("siteStorage", [&] { ++clears; });
        const auto summary = manager.storageSummary();
        QCOMPARE(summary.value("siteStorage").toMap().value("bytes").toInt(), 16);
        QCOMPARE(summary.value("totalBytes").toInt(), 36);
        QVERIFY(manager.resetLocalProfileData(profile, {{"cache",true}}).value("ok").toBool());
        QCOMPARE(manager.storageSummary().value("siteStorage").toMap().value("files").toInt(), 4);
        QVERIFY(manager.resetLocalProfileData(profile, {{"siteStorage",true}}).value("ok").toBool());
        QCOMPARE(clears, 1);
        for (const auto &name : dirs)
            QVERIFY(!QFileInfo::exists(engine + "/" + name));
        for (const auto &name : keep)
            QCOMPARE(readText(profile + "/" + name), "keep");
        QVERIFY(QFile::link(profile, engine + "/IndexedDB"));
        manager.resetLocalProfileData(profile, {{"siteStorage",true}});
        QCOMPARE(readText(profile + "/workspace.ini"), "keep");
    }

    void remoteSubscription() {
        QTemporaryDir root;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QByteArray body = "||subscribed.example^\npage.example##.sponsored\n";
        QByteArray status = "200 OK";
        int requests = 0;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                socket->readAll();
                ++requests;
                socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
        const QString url = QString("http://127.0.0.1:%1/list").arg(server.serverPort());
        ContentBlocker blocker(root.path());
        QVERIFY(ContentBlocker::validSubscriptionUrl("https://lists.example/test"));
        QVERIFY(ContentBlocker::validSubscriptionUrl("http://localhost/test"));
        for (const auto *bad : {"file:///test", "http://example.org/", "https://user:pass@example.org",
                                "http://localhost.evil.org", "ftp://localhost/"})
            QVERIFY(!blocker.addSubscription("bad", bad));
        QVERIFY(blocker.addSubscription("remote", url));
        auto list = [&] { return blocker.filterLists().last().toMap(); };
        QTRY_VERIFY(!list().value("updating").toBool());
        QCOMPARE(list().value("ruleCount").toInt(), 2);
        QVERIFY(!list().value("lastUpdated").toString().isEmpty());
        const auto id = list().value("id").toString();
        const QUrl ad("https://subscribed.example/ad");
        QVERIFY(blocker.shouldBlock(ad));
        QVERIFY(blocker.cosmeticCssForHost("page.example").contains(".sponsored"));
        QVERIFY(blocker.setFilterListEnabled(id, false));
        QVERIFY(!blocker.shouldBlock(ad));
        QVERIFY(!blocker.refreshSubscription(id));
        QVERIFY(blocker.setFilterListEnabled(id, true));
        body = QByteArray(4194305, 'x');
        QVERIFY(blocker.refreshSubscription(id));
        QTRY_VERIFY(!list().value("updating").toBool());
        QVERIFY(!list().value("lastError").toString().isEmpty());
        body = "||other.example^";
        status = "302 Found\r\nLocation: file:///bad";
        QVERIFY(blocker.refreshSubscription(id));
        QTRY_VERIFY(!list().value("updating").toBool());
        QVERIFY(!list().value("lastError").toString().isEmpty());
        QVERIFY(blocker.shouldBlock(ad));
        ContentBlocker priv(root.path(), true);
        QVERIFY(!priv.addSubscription("private", url));
        QVERIFY(!priv.refreshSubscription(id));
        ContentBlocker reload(root.path());
        QVERIFY(reload.shouldBlock(ad));
        QCOMPARE(requests, 3);
        QVERIFY(reload.removeFilterList(id));
        QVERIFY(!reload.shouldBlock(ad));
        QVERIFY(!ContentBlocker(root.path()).shouldBlock(ad));
    }

    void builtInRulesAndExemptions() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        ContentBlocker blocker(dir.path(), false);
        QVERIFY(blocker.enabled());
        QVERIFY(blocker.cosmeticEnabled());
        QVERIFY(!blocker.filterLists().isEmpty());
        QCOMPARE(blocker.blockedCount(), 0);

        // Built-in default list blocks well-known ad/tracker domains and subdomains.
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://doubleclick.net/ad.js")),
                                    QUrl(QStringLiteral("https://news.example/article"))));
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://stats.g.doubleclick.net/r/collect")),
                                    QUrl(QStringLiteral("https://news.example/article"))));
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://www.google-analytics.com/analytics.js")),
                                    QUrl(QStringLiteral("https://news.example/article"))));

        // Benign sites are not blocked.
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("https://example.com/index.html")),
                                     QUrl(QStringLiteral("https://example.com/"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("https://notdoubleclick.net/app.js")),
                                     QUrl(QStringLiteral("https://example.com/"))));

        // Internal schemes and localhost/127.0.0.1 are NEVER blocked even with aggressive custom rules.
        QVERIFY(blocker.addCustomRule(QStringLiteral("/ad-fixture.js")));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("waypoint://settings/privacy"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("qrc:/Main.qml"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("data:text/html,<h1>Hi</h1>"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("http://localhost:8080/ad-fixture.js"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("http://127.0.0.1:9123/ad-fixture.js"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("http://[::1]:8080/ad-fixture.js"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("http://app.localhost/ad-fixture.js"))));
        // Same path on a remote host IS blocked.
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://remote.example/ad-fixture.js"))));
    }

    void easyListNetworkExceptionAndOptions() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        ContentBlocker blocker(dir.path(), false);
        QVERIFY(blocker.setFilterListEnabled(QStringLiteral("waypoint-default"), false));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("https://doubleclick.net/ad.js"))));

        // Domain anchor, plain domain, hosts syntax, wildcard, exception, and $third-party.
        QVERIFY(blocker.addCustomRule(QStringLiteral("||ads.example.org^")));
        QVERIFY(blocker.addCustomRule(QStringLiteral("@@||safe.ads.example.org^")));
        QVERIFY(blocker.addCustomRule(QStringLiteral("tracker.example.net")));
        QVERIFY(blocker.addCustomRule(QStringLiteral("0.0.0.0 telemetry.example.io")));
        QVERIFY(blocker.addCustomRule(QStringLiteral("||cdn.example.com/pixel/*$third-party")));
        // Reject duplicates and comments.
        QVERIFY(!blocker.addCustomRule(QStringLiteral("||ads.example.org^")));
        QVERIFY(!blocker.addCustomRule(QStringLiteral("! comment line")));
        QVERIFY(!blocker.addCustomRule(QStringLiteral("   ")));

        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://ads.example.org/banner.js"))));
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://sub.ads.example.org/x.js"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("https://safe.ads.example.org/ok.js"))));
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://tracker.example.net/t.gif"))));
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://telemetry.example.io/ping"))));

        // $third-party only blocks cross-site requests.
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://cdn.example.com/pixel/1.gif")),
                                    QUrl(QStringLiteral("https://publisher.other/story"))));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("https://cdn.example.com/pixel/1.gif")),
                                     QUrl(QStringLiteral("https://www.example.com/page"))));

        // Removing custom rule stops blocking.
        QVERIFY(blocker.removeCustomRule(QStringLiteral("tracker.example.net")));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("https://tracker.example.net/t.gif"))));
    }

    void allowlistDisabledToggleAndImportedLists() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        ContentBlocker blocker(dir.path(), false);
        QSignalSpy changedSpy(&blocker, &ContentBlocker::changed);

        const QUrl adUrl(QStringLiteral("https://doubleclick.net/ad.js"));
        const QUrl siteUrl(QStringLiteral("https://trusted.example.com/article"));

        QVERIFY(blocker.shouldBlock(adUrl, siteUrl));

        // Allowlisting first-party host disables blocking for requests on that site.
        blocker.setHostAllowlisted(QStringLiteral("https://Trusted.Example.com/path"), true);
        QCOMPARE(blocker.allowlistedHosts(), QStringList{QStringLiteral("trusted.example.com")});
        QVERIFY(blocker.isHostAllowlisted(QStringLiteral("trusted.example.com")));
        QVERIFY(blocker.isHostAllowlisted(QStringLiteral("sub.trusted.example.com")));
        QVERIFY(!blocker.shouldBlock(adUrl, siteUrl));
        QVERIFY(blocker.shouldBlock(adUrl, QUrl(QStringLiteral("https://other.example/"))));

        // Removing from allowlist re-enables blocking.
        blocker.setHostAllowlisted(QStringLiteral("trusted.example.com"), false);
        QVERIFY(blocker.allowlistedHosts().isEmpty());
        QVERIFY(blocker.shouldBlock(adUrl, siteUrl));

        // Master toggle disables everything.
        blocker.setEnabled(false);
        QVERIFY(!blocker.shouldBlock(adUrl, siteUrl));
        blocker.setEnabled(true);
        QVERIFY(blocker.shouldBlock(adUrl, siteUrl));

        // Importing an EasyList fixture adds a list with ISO timestamp and active rules.
        const QString listText = QStringLiteral(
            "[Adblock Plus 2.0]\n"
            "! Title: Custom Fixture\n"
            "||imported-ads.example^\n"
            "news.example##.imported-banner\n");
        QVERIFY(blocker.importFilterList(QStringLiteral("Fixture List"), listText));
        QVERIFY(blocker.shouldBlock(QUrl(QStringLiteral("https://imported-ads.example/a.js"))));
        QVERIFY(blocker.cosmeticCssForHost(QStringLiteral("news.example")).contains(QStringLiteral(".imported-banner")));

        QString importedId;
        for (const QVariant &item : blocker.filterLists()) {
            const QVariantMap map = item.toMap();
            if (map.value(QStringLiteral("name")).toString() == QStringLiteral("Fixture List")) {
                importedId = map.value(QStringLiteral("id")).toString();
                QCOMPARE(map.value(QStringLiteral("ruleCount")).toInt(), 2);
                QCOMPARE(map.value(QStringLiteral("builtIn")).toBool(), false);
                QVERIFY(!map.value(QStringLiteral("updatedAt")).toString().isEmpty());
            }
        }
        QVERIFY(!importedId.isEmpty());

        // Built-in list cannot be deleted, imported list can be toggled and deleted.
        QVERIFY(!blocker.removeFilterList(QStringLiteral("waypoint-default")));
        QVERIFY(blocker.setFilterListEnabled(importedId, false));
        QVERIFY(!blocker.shouldBlock(QUrl(QStringLiteral("https://imported-ads.example/a.js"))));
        QVERIFY(blocker.removeFilterList(importedId));
        QVERIFY(changedSpy.size() >= 5);
    }

    void cosmeticCssFiltering() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        ContentBlocker blocker(dir.path(), false);

        // Built-in cosmetic rules apply globally on remote hosts.
        const QString defaultCss = blocker.cosmeticCssForHost(QStringLiteral("article.example.com"));
        QVERIFY(defaultCss.contains(QStringLiteral(".ad-banner")));
        QVERIFY(defaultCss.contains(QStringLiteral("[data-ad-slot]")));
        QVERIFY(defaultCss.endsWith(QStringLiteral(" { display: none !important; }")));

        // Never inject cosmetic rules on localhost/127.0.0.1.
        QVERIFY(blocker.cosmeticCssForHost(QStringLiteral("localhost")).isEmpty());
        QVERIFY(blocker.cosmeticCssForHost(QStringLiteral("127.0.0.1")).isEmpty());

        // Domain-scoped cosmetic rules, negated subdomains, and #@# exceptions.
        QVERIFY(blocker.addCustomRule(QStringLiteral("example.com,~docs.example.com##.promo-strip")));
        QVERIFY(blocker.addCustomRule(QStringLiteral("example.com#@#.ad-banner")));

        const QString exampleCss = blocker.cosmeticCssForHost(QStringLiteral("www.example.com"));
        QVERIFY(exampleCss.contains(QStringLiteral(".promo-strip")));
        QVERIFY(!exampleCss.contains(QStringLiteral(".ad-banner")));

        const QString docsCss = blocker.cosmeticCssForHost(QStringLiteral("docs.example.com"));
        QVERIFY(!docsCss.contains(QStringLiteral(".promo-strip")));
        QVERIFY(!docsCss.contains(QStringLiteral(".ad-banner")));

        const QString otherCss = blocker.cosmeticCssForHost(QStringLiteral("other.org"));
        QVERIFY(!otherCss.contains(QStringLiteral(".promo-strip")));
        QVERIFY(otherCss.contains(QStringLiteral(".ad-banner")));

        // Allowlist and cosmeticEnabled toggle suppress CSS.
        blocker.setHostAllowlisted(QStringLiteral("other.org"), true);
        QVERIFY(blocker.cosmeticCssForHost(QStringLiteral("other.org")).isEmpty());
        blocker.setHostAllowlisted(QStringLiteral("other.org"), false);
        QVERIFY(!blocker.cosmeticCssForHost(QStringLiteral("other.org")).isEmpty());

        blocker.setCosmeticEnabled(false);
        QVERIFY(blocker.cosmeticCssForHost(QStringLiteral("other.org")).isEmpty());
    }

    void persistenceAndPrivateModeIsolation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        {
            ContentBlocker blocker(dir.path(), false);
            blocker.setCosmeticEnabled(false);
            blocker.setHostAllowlisted(QStringLiteral("allow.example"), true);
            QVERIFY(blocker.addCustomRule(QStringLiteral("||persisted-ad.example^")));
            QVERIFY(blocker.importFilterList(QStringLiteral("Saved List"), QStringLiteral("||saved-list.example^\n")));
            QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("privacy.ini"))));
        }

        // Reloading from the same profile directory restores every setting.
        {
            ContentBlocker reloaded(dir.path(), false);
            QCOMPARE(reloaded.enabled(), true);
            QCOMPARE(reloaded.cosmeticEnabled(), false);
            QCOMPARE(reloaded.allowlistedHosts(), QStringList{QStringLiteral("allow.example")});
            QCOMPARE(reloaded.customRules(), QStringList{QStringLiteral("||persisted-ad.example^")});
            QVERIFY(reloaded.shouldBlock(QUrl(QStringLiteral("https://persisted-ad.example/a.js"))));
            QVERIFY(reloaded.shouldBlock(QUrl(QStringLiteral("https://saved-list.example/b.js"))));
        }

        // Private mode keeps changes in memory and never touches disk.
        QTemporaryDir privateDir;
        QVERIFY(privateDir.isValid());
        {
            ContentBlocker priv(privateDir.path(), true);
            priv.setEnabled(false);
            priv.setHostAllowlisted(QStringLiteral("ephemeral.example"), true);
            QVERIFY(priv.addCustomRule(QStringLiteral("||private-only.example^")));
            QVERIFY(!QFileInfo::exists(privateDir.filePath(QStringLiteral("privacy.ini"))));
        }
        {
            ContentBlocker fresh(privateDir.path(), false);
            QVERIFY(fresh.enabled());
            QVERIFY(fresh.allowlistedHosts().isEmpty());
            QVERIFY(fresh.customRules().isEmpty());
        }
    }

    void storageSummaryAndAllowlistedReset() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString profileDir = root.filePath(QStringLiteral("profile"));
        const QString outsideDir = root.filePath(QStringLiteral("outside"));
        QVERIFY(QDir().mkpath(profileDir));
        QVERIFY(QDir().mkpath(outsideDir));

        QVERIFY(writeFile(profileDir + QStringLiteral("/chats.ini"), QByteArray(100, 'c')));
        QVERIFY(writeFile(profileDir + QStringLiteral("/meetings/note1.md"), QByteArray(250, 'm')));
        QVERIFY(writeFile(profileDir + QStringLiteral("/workspace.ini"), QByteArray(150, 'w')));
        QVERIFY(writeFile(profileDir + QStringLiteral("/privacy.ini"), QByteArray(80, 'p')));
        QVERIFY(writeFile(profileDir + QStringLiteral("/settings.ini"), QByteArray(40, 's')));
        QVERIFY(writeFile(profileDir + QStringLiteral("/cache/entry.bin"), QByteArray(500, 'x')));
        QVERIFY(writeFile(profileDir + QStringLiteral("/waypoint.lock"), QByteArray(12, 'l')));
        QVERIFY(writeFile(profileDir + QStringLiteral("/keep-me.txt"), QByteArray(30, 'k')));
        QVERIFY(writeFile(outsideDir + QStringLiteral("/secret.txt"), QByteArray(64, 'z')));

        // Create a symlink inside profileDir pointing to outsideDir under an allowlisted dir name ("reports").
        QVERIFY(QFile::link(outsideDir, profileDir + QStringLiteral("/reports")));

        SiteDataManager manager(profileDir, false);
        const QVariantMap summary = manager.storageSummary();
        QVERIFY(summary.value(QStringLiteral("profileExists")).toBool());
        QCOMPARE(summary.value(QStringLiteral("chats")).toMap().value(QStringLiteral("bytes")).toLongLong(), 100);
        QCOMPARE(summary.value(QStringLiteral("meetings")).toMap().value(QStringLiteral("bytes")).toLongLong(), 250);
        QCOMPARE(summary.value(QStringLiteral("workspace")).toMap().value(QStringLiteral("bytes")).toLongLong(), 150);
        QCOMPARE(summary.value(QStringLiteral("settings")).toMap().value(QStringLiteral("bytes")).toLongLong(), 120);
        QCOMPARE(summary.value(QStringLiteral("webData")).toMap().value(QStringLiteral("bytes")).toLongLong(), 530);
        QCOMPARE(summary.value(QStringLiteral("totalBytes")).toLongLong(), 1150);
        QCOMPARE(summary.value(QStringLiteral("totalFiles")).toInt(), 7);
        QVERIFY(!summary.value(QStringLiteral("totalFormatted")).toString().isEmpty());

        // Clear WebEngine data rejects null/non-profile QObject safely.
        QObject dummy;
        QVERIFY(!manager.clearWebEngineData(nullptr, true, true, true));
        QVERIFY(!manager.clearWebEngineData(&dummy, true, true, true));

        // Reset selected allowlisted scopes + attempt traversal & symlink escape.
        const QVariantMap scopes{
            {QStringLiteral("chats"), true},
            {QStringLiteral("meetings"), true},
            {QStringLiteral("reports"), true},
            {QStringLiteral("cache"), true},
            {QStringLiteral("keep-me.txt"), true},
            {QStringLiteral("../outside/secret.txt"), true},
        };
        const QVariantMap resetResult = manager.resetLocalProfileData(profileDir, scopes);
        QVERIFY(resetResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(resetResult.value(QStringLiteral("removedFiles")).toInt(), 3);

        // Selected allowlisted targets are gone.
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/chats.ini")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/meetings")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/cache")));

        // Unselected allowlisted files, lock file, arbitrary files, and symlinked outside dir remain intact!
        QVERIFY(QFileInfo::exists(profileDir + QStringLiteral("/workspace.ini")));
        QVERIFY(QFileInfo::exists(profileDir + QStringLiteral("/privacy.ini")));
        QVERIFY(QFileInfo::exists(profileDir + QStringLiteral("/settings.ini")));
        QVERIFY(QFileInfo::exists(profileDir + QStringLiteral("/waypoint.lock")));
        QVERIFY(QFileInfo::exists(profileDir + QStringLiteral("/keep-me.txt")));
        QVERIFY(QFileInfo::exists(outsideDir + QStringLiteral("/secret.txt")));

        // Private manager refuses reset even when profileDir is explicitly provided.
        SiteDataManager privManager(profileDir, true);
        const QVariantMap privResultEmpty = privManager.resetLocalProfileData(QString(), {{QStringLiteral("privacy"), true}});
        QVERIFY(!privResultEmpty.value(QStringLiteral("ok")).toBool());
        const QVariantMap privResultExplicit = privManager.resetLocalProfileData(profileDir, {{QStringLiteral("privacy"), true}});
        QVERIFY(!privResultExplicit.value(QStringLiteral("ok")).toBool());
        QVERIFY(QFileInfo::exists(profileDir + QStringLiteral("/privacy.ini")));
    }

    void exportSupportLogRedactsSecretsAndPaths() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString fakeHome = root.filePath(QStringLiteral("home-alice"));
        const QString profileDir = fakeHome + QStringLiteral("/.local/share/waypoint/profiles/default");
        const QString exportDir = root.filePath(QStringLiteral("exports"));
        QVERIFY(QDir().mkpath(profileDir));
        QVERIFY(writeFile(profileDir + QStringLiteral("/chats.ini"), QByteArray(42, 'a')));

        const QByteArray oldHome = qgetenv("HOME");
        qputenv("HOME", fakeHome.toUtf8());
        const auto restoreHome = qScopeGuard([oldHome]() {
            if (oldHome.isNull())
                qunsetenv("HOME");
            else
                qputenv("HOME", oldHome);
        });

        SiteDataManager manager(profileDir, false);
        const QVariantMap diagnostics{
            {QStringLiteral("blockedCount"), 17},
            {QStringLiteral("contentBlockerEnabled"), true},
            {QStringLiteral("lastPageUrl"), QStringLiteral("https://alice:hunter2@app.example.com/dashboard?token=supersecret&tab=2#access_token=frag999")},
            {QStringLiteral("rawUrlObj"), QUrl(QStringLiteral("https://bob:pw123@site.example.org/item?apikey=leakme#priv"))},
            {QStringLiteral("configPath"), fakeHome + QStringLiteral("/.config/waypoint/config.ini")},
            {QStringLiteral("api_key"), QStringLiteral("sk-live-999999999999")},
            {QStringLiteral("authToken"), QStringLiteral("tok_very_secret_value")},
            {QStringLiteral("cookie"), QStringLiteral("session_id=cookie_secret_val")},
            {QStringLiteral("password"), QStringLiteral("my-real-password")},
            {QStringLiteral("clientSecret"), QStringLiteral("client_secret_val")},
            {QStringLiteral("authorization"), QStringLiteral("Bearer eyJhbGciOiJIUzI1NiJ9.payload")},
            {QStringLiteral("meetingTranscript"), QStringLiteral("Private board meeting discussion")},
            {QStringLiteral("lastMessage"), QStringLiteral("User private chat message")},
            {QStringLiteral("companionMemory"), QStringLiteral("User personal memory text")},
            {QStringLiteral("diagnosticNote"), QStringLiteral("Header was Authorization: Bearer inline_jwt_secret and api_key=sk-inline12345678")},
            {QStringLiteral("nested"), QVariantMap{
                {QStringLiteral("safeFlag"), true},
                {QStringLiteral("userSecret"), QStringLiteral("nested_secret_value")},
            }},
        };

        const QVariantMap dirResult = manager.exportSupportLog(exportDir, diagnostics);
        QVERIFY(dirResult.value(QStringLiteral("ok")).toBool());
        const QString logPath = dirResult.value(QStringLiteral("path")).toString();
        QVERIFY(QFileInfo::exists(logPath));
        QVERIFY(QFileInfo(logPath).fileName().startsWith(QStringLiteral("waypoint-support-log-")));
        QVERIFY(logPath.endsWith(QStringLiteral(".md")));

        const QString content = readText(logPath);
        QVERIFY(content.contains(QStringLiteral("# Waypoint Support Log")));
        QVERIFY(content.contains(QStringLiteral("blockedCount: 17")));
        QVERIFY(content.contains(QStringLiteral("contentBlockerEnabled: true")));
        QVERIFY(content.contains(QStringLiteral("https://app.example.com/dashboard")));
        QVERIFY(content.contains(QStringLiteral("https://site.example.org/item")));
        QVERIFY(content.contains(QStringLiteral("~/.local/share/waypoint/profiles/default")));
        QVERIFY(content.contains(QStringLiteral("~/.config/waypoint/config.ini")));
        QVERIFY(content.contains(QStringLiteral("[REDACTED]")));

        // Verify strict absence of every secret, query string, fragment, userinfo, and raw $HOME path.
        const QStringList forbidden{
            fakeHome,
            QStringLiteral("alice:hunter2"),
            QStringLiteral("hunter2"),
            QStringLiteral("supersecret"),
            QStringLiteral("frag999"),
            QStringLiteral("bob:pw123"),
            QStringLiteral("pw123"),
            QStringLiteral("leakme"),
            QStringLiteral("sk-live-999999999999"),
            QStringLiteral("tok_very_secret_value"),
            QStringLiteral("cookie_secret_val"),
            QStringLiteral("my-real-password"),
            QStringLiteral("client_secret_val"),
            QStringLiteral("eyJhbGciOiJIUzI1NiJ9"),
            QStringLiteral("Private board meeting discussion"),
            QStringLiteral("User private chat message"),
            QStringLiteral("User personal memory text"),
            QStringLiteral("inline_jwt_secret"),
            QStringLiteral("sk-inline12345678"),
            QStringLiteral("nested_secret_value"),
        };
        for (const QString &secret : forbidden) {
            QVERIFY2(!content.contains(secret),
                     qPrintable(QStringLiteral("Support log leaked forbidden string: ") + secret));
        }

        // Exact file path export works too.
        const QString exactPath = root.filePath(QStringLiteral("custom/support.md"));
        const QVariantMap exactResult = manager.exportSupportLog(exactPath, {{QStringLiteral("okCount"), 3}});
        QVERIFY(exactResult.value(QStringLiteral("ok")).toBool());
        QCOMPARE(exactResult.value(QStringLiteral("path")).toString(), exactPath);
        QVERIFY(readText(exactPath).contains(QStringLiteral("okCount: 3")));
    }

    void resetClearsLiveInMemoryStateAndPreventsWriteBack() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString profileDir = root.filePath(QStringLiteral("live-profile"));
        const QString otherDir = root.filePath(QStringLiteral("other-profile"));
        QVERIFY(QDir().mkpath(profileDir));
        QVERIFY(QDir().mkpath(otherDir));

        // Seed a persisted meeting record before constructing Meetings so its in-memory list is populated.
        {
            const QString meetingsDir = profileDir + QStringLiteral("/meetings");
            QVERIFY(QDir().mkpath(meetingsDir));
            QSettings meetingSeed(meetingsDir + QStringLiteral("/meetings.ini"), QSettings::IniFormat);
            QVariantList seededRecords;
            seededRecords.append(QVariantMap{
                {QStringLiteral("id"), QStringLiteral("0123456789abcdef0123456789abcdef")},
                {QStringLiteral("title"), QStringLiteral("Weekly Sync")},
                {QStringLiteral("state"), QStringLiteral("saved")},
            });
            meetingSeed.setValue(QStringLiteral("records"), seededRecords);
            meetingSeed.sync();
        }

        BrowserSettings browserSettings(profileDir, false);
        ContentBlocker contentBlocker(profileDir, false);
        ModelPrefs modelPrefs(profileDir, false);
        CompanionExtras companionExtras(profileDir, false);
        ChatHistory chatHistory(profileDir + QStringLiteral("/chats.ini"), true);
        Workspace workspace(profileDir + QStringLiteral("/workspace.ini"));
        workspace.setBrowserSettings(&browserSettings);
        RoutineScheduler routines(workspace, profileDir + QStringLiteral("/routines.ini"), true);
        Meetings meetings(workspace, profileDir + QStringLiteral("/meetings"), true);

        // Populate every live object with non-default state persisted to disk.
        browserSettings.setSearchEngine(QStringLiteral("kagi"));
        browserSettings.setStartupBehavior(QStringLiteral("homepage"));
        browserSettings.setHomepage(QStringLiteral("https://custom.example/home"));
        QVERIFY(browserSettings.setShortcut(QStringLiteral("reload"), QStringLiteral("F5")));

        contentBlocker.setEnabled(false);
        contentBlocker.setCosmeticEnabled(false);
        contentBlocker.setHostAllowlisted(QStringLiteral("allow.example"), true);
        QVERIFY(contentBlocker.addCustomRule(QStringLiteral("||stale-rule.example^")));
        QVERIFY(contentBlocker.importFilterList(QStringLiteral("Extra List"), QStringLiteral("||extra-ad.example^\n")));

        QVERIFY(modelPrefs.saveDefaults({{QStringLiteral("model"), QStringLiteral("o3")},
                                         {QStringLiteral("effort"), QStringLiteral("high")}}));
        QVERIFY(modelPrefs.saveChatOptions(QStringLiteral("chat-1"), {{QStringLiteral("model"), QStringLiteral("gpt-5")}}));

        QVERIFY(companionExtras.setAvatar(QStringLiteral("Researcher"), QStringLiteral("R"), QStringLiteral("#112233")));

        const QString oldChatId = chatHistory.appendExchange(QString(), QStringLiteral("Old question"), QStringLiteral("Old answer"));
        QVERIFY(!oldChatId.isEmpty());
        QVERIFY(chatHistory.select(oldChatId));
        QVERIFY(chatHistory.setUnread(oldChatId, true));
        QCOMPARE(chatHistory.unreadCount(), 1);

        workspace.toggleBookmark(QUrl(QStringLiteral("https://bookmark.example/")), QStringLiteral("Bookmark"));
        workspace.visit(QUrl(QStringLiteral("https://visited.example/")), QStringLiteral("Visited"));
        workspace.saveReport(QStringLiteral("Old Report"), QStringLiteral("Old report body"));
        QVERIFY(routines.add(QStringLiteral("Morning Brief"), QStringLiteral("Check headlines"),
                             QDateTime::currentDateTime().addSecs(3600), 60));
        QCOMPARE(meetings.entries().size(), 1);

        SiteDataManager manager(profileDir, false);
        manager.registerResetHandler(QStringLiteral("chats"), [&chatHistory] { chatHistory.reset(); });
        manager.registerResetHandler(QStringLiteral("meetings"), [&meetings] { meetings.reset(); });
        manager.registerResetHandler(QStringLiteral("reports"), [&workspace] { workspace.clearReports(); });
        manager.registerResetHandler(QStringLiteral("settings"), [&browserSettings] { browserSettings.reset(); });
        manager.registerResetHandler(QStringLiteral("privacy"), [&contentBlocker] { contentBlocker.reset(); });
        manager.registerResetHandler(QStringLiteral("models"), [&modelPrefs] { modelPrefs.reset(); });
        manager.registerResetHandler(QStringLiteral("companions"), [&companionExtras] { companionExtras.reset(); });
        manager.registerResetHandler(QStringLiteral("workspace"), [&workspace] { workspace.reset(); });
        manager.registerResetHandler(QStringLiteral("workspace"), [&routines] { routines.reset(); });

        // Resetting a different profile directory must NOT touch live objects bound to profileDir.
        QVERIFY(writeFile(otherDir + QStringLiteral("/settings.ini"), QByteArray("stub")));
        const QVariantMap otherResult = manager.resetLocalProfileData(otherDir, {{QStringLiteral("settings"), true}});
        QVERIFY(otherResult.value(QStringLiteral("ok")).toBool());
        QVERIFY(otherResult.value(QStringLiteral("resetScopes")).toStringList().isEmpty());
        QCOMPARE(browserSettings.searchEngine(), QStringLiteral("kagi"));

        // Resetting only reports clears Workspace::reports() while leaving bookmarks and settings intact.
        const QVariantMap reportsReset = manager.resetLocalProfileData(profileDir, {{QStringLiteral("reports"), true}});
        QVERIFY(reportsReset.value(QStringLiteral("ok")).toBool());
        QVERIFY(reportsReset.value(QStringLiteral("resetScopes")).toStringList().contains(QStringLiteral("reports")));
        QVERIFY(workspace.reports().isEmpty());
        QCOMPARE(workspace.bookmarks().size(), 1);
        QCOMPARE(browserSettings.searchEngine(), QStringLiteral("kagi"));

        // Resetting all live scopes clears files on disk AND reinitializes every running object in memory.
        const QVariantMap allScopes{
            {QStringLiteral("chats"), true},
            {QStringLiteral("meetings"), true},
            {QStringLiteral("settings"), true},
            {QStringLiteral("privacy"), true},
            {QStringLiteral("models"), true},
            {QStringLiteral("companions"), true},
            {QStringLiteral("workspace"), true},
        };
        const QVariantMap resetAll = manager.resetLocalProfileData(profileDir, allScopes);
        QVERIFY(resetAll.value(QStringLiteral("ok")).toBool());
        const QStringList resetScopes = resetAll.value(QStringLiteral("resetScopes")).toStringList();
        for (const QString &scope : QStringList{QStringLiteral("chats"), QStringLiteral("companions"),
                                                QStringLiteral("meetings"), QStringLiteral("models"),
                                                QStringLiteral("privacy"), QStringLiteral("settings"),
                                                QStringLiteral("workspace")}) {
            QVERIFY2(resetScopes.contains(scope), qPrintable(QStringLiteral("Missing reset scope: ") + scope));
        }

        // Verify in-memory state is immediately cleared/reinitialized.
        QCOMPARE(browserSettings.searchEngine(), QStringLiteral("duckduckgo"));
        QCOMPARE(browserSettings.startupBehavior(), QStringLiteral("restore"));
        QVERIFY(browserSettings.homepage().isEmpty());
        QCOMPARE(browserSettings.shortcut(QStringLiteral("reload")), QStringLiteral("Ctrl+R"));

        QVERIFY(contentBlocker.enabled());
        QVERIFY(contentBlocker.cosmeticEnabled());
        QVERIFY(contentBlocker.allowlistedHosts().isEmpty());
        QVERIFY(contentBlocker.customRules().isEmpty());
        QCOMPARE(contentBlocker.filterLists().size(), 1);
        QVERIFY(!contentBlocker.shouldBlock(QUrl(QStringLiteral("https://stale-rule.example/a.js"))));

        QVERIFY(modelPrefs.defaults().value(QStringLiteral("model")).toString().isEmpty());
        QVERIFY(modelPrefs.defaults().value(QStringLiteral("effort")).toString().isEmpty());
        QVERIFY(!modelPrefs.hasChatOptions(QStringLiteral("chat-1")));

        QVERIFY(companionExtras.profile(QStringLiteral("Researcher")).value(QStringLiteral("badge")).toString().isEmpty());
        QVERIFY(chatHistory.selected().isEmpty());
        QVERIFY(chatHistory.search(QString(), false).isEmpty());
        QCOMPARE(chatHistory.unreadCount(), 0);
        QVERIFY(meetings.entries().isEmpty());
        QVERIFY(workspace.bookmarks().isEmpty());
        QVERIFY(workspace.history().isEmpty());
        QVERIFY(workspace.reports().isEmpty());
        QVERIFY(routines.routines().isEmpty());

        // Verify deleted files were not immediately recreated on disk.
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/chats.ini")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/settings.ini")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/privacy.ini")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/models.ini")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/companions.ini")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/workspace.ini")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/routines.ini")));
        QVERIFY(!QFileInfo::exists(profileDir + QStringLiteral("/meetings")));

        // Subsequent mutations on the same running objects must NEVER write back stale pre-reset values.
        browserSettings.setSearchEngine(QStringLiteral("google"));
        contentBlocker.setHostAllowlisted(QStringLiteral("fresh.example"), true);
        QVERIFY(modelPrefs.saveDefaults({{QStringLiteral("model"), QStringLiteral("gpt-4.1")}}));
        const QString freshChatId = chatHistory.appendExchange(QString(), QStringLiteral("Fresh Q"), QStringLiteral("Fresh A"));
        QVERIFY(!freshChatId.isEmpty());

        BrowserSettings reloadedSettings(profileDir, false);
        QCOMPARE(reloadedSettings.searchEngine(), QStringLiteral("google"));
        QVERIFY(reloadedSettings.homepage().isEmpty());
        QCOMPARE(reloadedSettings.shortcut(QStringLiteral("reload")), QStringLiteral("Ctrl+R"));

        ContentBlocker reloadedBlocker(profileDir, false);
        QCOMPARE(reloadedBlocker.allowlistedHosts(), QStringList{QStringLiteral("fresh.example")});
        QVERIFY(reloadedBlocker.customRules().isEmpty());
        QCOMPARE(reloadedBlocker.filterLists().size(), 1);

        ModelPrefs reloadedModels(profileDir, false);
        QCOMPARE(reloadedModels.defaults().value(QStringLiteral("model")).toString(), QStringLiteral("gpt-4.1"));
        QVERIFY(!reloadedModels.hasChatOptions(QStringLiteral("chat-1")));

        ChatHistory reloadedChats(profileDir + QStringLiteral("/chats.ini"), true);
        const QVariantList reloadedThreads = reloadedChats.search(QString(), false);
        QCOMPARE(reloadedThreads.size(), 1);
        QVERIFY(reloadedChats.chat(oldChatId).isEmpty());
        QCOMPARE(reloadedChats.chat(freshChatId).value(QStringLiteral("id")).toString(), freshChatId);
    }
};

QTEST_GUILESS_MAIN(PrivacyBlockerTests)
#include "privacy_blocker_tests.moc"
