#include "browsersettings.h"
#include "reportexport.h"
#include "resulttable.h"
#include "tablifecycle.h"
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

class BrowserPolishTests : public QObject {
    Q_OBJECT

private slots:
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
};

QTEST_GUILESS_MAIN(BrowserPolishTests)
#include "browser_polish_tests.moc"
