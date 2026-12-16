#include "contentblocker.h"
#include "sitedatamanager.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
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
};

QTEST_GUILESS_MAIN(PrivacyBlockerTests)
#include "privacy_blocker_tests.moc"
