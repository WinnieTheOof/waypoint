#include "extensionregistry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

namespace {
bool writeFile(const QString &path, const QByteArray &content) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(content) == content.size();
}
}

class ExtensionsTests : public QObject {
    Q_OBJECT

private slots:
    void manifestValidationInstallTogglePersistencePrivateAndReset() {
        QTemporaryDir profileDir;
        QTemporaryDir extRoot;
        QVERIFY(profileDir.isValid());
        QVERIFY(extRoot.isValid());

        const QString validExtDir = extRoot.filePath(QStringLiteral("sample-mv3"));
        QVERIFY(QDir().mkpath(validExtDir));
        QVERIFY(writeFile(validExtDir + QStringLiteral("/manifest.json"),
            "{\"manifest_version\":3,\"name\":\"Sample Helper\",\"version\":\"1.2.0\","
            "\"description\":\"Test extension\",\"permissions\":[\"storage\",\"activeTab\"],"
            "\"host_permissions\":[\"https://example.com/*\"],"
            "\"action\":{\"default_popup\":\"popup.html\"}}"));

        const QString badExtDir = extRoot.filePath(QStringLiteral("broken-ext"));
        QVERIFY(QDir().mkpath(badExtDir));
        QVERIFY(writeFile(badExtDir + QStringLiteral("/manifest.json"), "{\"name\":\"Missing Version\"}"));

        ExtensionRegistry reg(profileDir.path(), false);
        QSignalSpy spy(&reg, &ExtensionRegistry::changed);

        // Bad manifest and missing folder are rejected cleanly.
        QVERIFY(!reg.inspectManifest(extRoot.filePath(QStringLiteral("missing"))).value(QStringLiteral("ok")).toBool());
        QVERIFY(!reg.installUnpacked(badExtDir).value(QStringLiteral("ok")).toBool());
        QCOMPARE(reg.extensions().size(), 0);

        // Valid MV3 extension installs and extracts permissions.
        const QVariantMap installed = reg.installUnpacked(validExtDir);
        QVERIFY(installed.value(QStringLiteral("ok")).toBool());
        const QString extId = installed.value(QStringLiteral("id")).toString();
        QCOMPARE(reg.extensions().size(), 1);
        const QVariantMap entry = reg.extensions().first().toMap();
        QCOMPARE(entry.value(QStringLiteral("name")).toString(), QStringLiteral("Sample Helper"));
        QCOMPARE(entry.value(QStringLiteral("version")).toString(), QStringLiteral("1.2.0"));
        QCOMPARE(entry.value(QStringLiteral("manifestVersion")).toInt(), 3);
        QCOMPARE(entry.value(QStringLiteral("permissions")).toStringList(),
                 (QStringList{QStringLiteral("storage"), QStringLiteral("activeTab")}));
        QCOMPARE(entry.value(QStringLiteral("hostPermissions")).toStringList(),
                 (QStringList{QStringLiteral("https://example.com/*")}));
        QCOMPARE(entry.value(QStringLiteral("actionPopup")).toString(), QStringLiteral("popup.html"));
        // Without a confirmed WebEngine loadFinished event, loadedInEngine must never falsely be true.
        QCOMPARE(entry.value(QStringLiteral("loadedInEngine")).toBool(), false);
        QVERIFY(entry.value(QStringLiteral("status")).toString() != QStringLiteral("Loaded in WebEngine"));

        // Duplicate install rejected cleanly.
        QVERIFY(!reg.installUnpacked(validExtDir).value(QStringLiteral("ok")).toBool());

        // Disable persists across reload.
        QVERIFY(reg.setEnabled(extId, false));
        ExtensionRegistry reloaded(profileDir.path(), false);
        QCOMPARE(reloaded.extensions().size(), 1);
        QCOMPARE(reloaded.extensions().first().toMap().value(QStringLiteral("enabled")).toBool(), false);

        // Reset removes persisted registry and clears in-memory state.
        reloaded.reset();
        QCOMPARE(reloaded.extensions().size(), 0);
        QVERIFY(!QFileInfo::exists(profileDir.filePath(QStringLiteral("extensions.ini"))));

        // Private mode refuses extension installation and writes no file.
        QTemporaryDir privDir;
        QVERIFY(privDir.isValid());
        ExtensionRegistry privReg(privDir.path(), true);
        QVERIFY(!privReg.installUnpacked(validExtDir).value(QStringLiteral("ok")).toBool());
        QVERIFY(!QFileInfo::exists(privDir.filePath(QStringLiteral("extensions.ini"))));
        QVERIFY(spy.size() >= 2);
    }

    void mv3AndMv2SurfacesCommandsTraversalRejectionPersistenceAndPageUrl() {
        QTemporaryDir profileDir;
        QTemporaryDir extRoot;
        QVERIFY(profileDir.isValid());
        QVERIFY(extRoot.isValid());

        // 1. MV3 extension with popup, side_panel, options_ui, and commands.
        const QString mv3Dir = extRoot.filePath(QStringLiteral("mv3-rich"));
        QVERIFY(QDir().mkpath(mv3Dir));
        QVERIFY(writeFile(mv3Dir + QStringLiteral("/manifest.json"),
            "{\"manifest_version\":3,\"name\":\"Rich MV3\",\"version\":\"2.0.0\","
            "\"action\":{\"default_popup\":\"./ui/popup.html\"},"
            "\"side_panel\":{\"default_path\":\"sidepanel/panel.html\"},"
            "\"options_ui\":{\"page\":\"options/index.html\"},"
            "\"commands\":{"
            "  \"_execute_action\":{\"suggested_key\":{\"default\":\"Ctrl+Shift+Y\",\"mac\":\"Command+Shift+Y\"},\"description\":\"Open popup\"},"
            "  \"toggle-panel\":{\"suggested_key\":{\"default\":\"Alt+P\"},\"description\":\"Toggle side panel\"}"
            "}}"));

        // 2. MV2 extension with browser_action, options_page, and traversal/external URL attempts.
        const QString mv2Dir = extRoot.filePath(QStringLiteral("mv2-compat"));
        QVERIFY(QDir().mkpath(mv2Dir));
        QVERIFY(writeFile(mv2Dir + QStringLiteral("/manifest.json"),
            "{\"manifest_version\":2,\"name\":\"Compat MV2\",\"version\":\"1.0.0\","
            "\"browser_action\":{\"default_popup\":\"legacy_popup.html\"},"
            "\"options_page\":\"legacy_options.html\"}"));

        const QString traversalDir = extRoot.filePath(QStringLiteral("traversal-ext"));
        QVERIFY(QDir().mkpath(traversalDir));
        QVERIFY(writeFile(traversalDir + QStringLiteral("/manifest.json"),
            "{\"manifest_version\":3,\"name\":\"Traversal Test\",\"version\":\"1.0.0\","
            "\"action\":{\"default_popup\":\"../escape.html\"},"
            "\"side_panel\":{\"default_path\":\"https://evil.test/panel.html\"},"
            "\"options_ui\":{\"page\":\"/abs/options.html\"}}"));

        ExtensionRegistry reg(profileDir.path(), false);

        const QVariantMap mv3Inspect = reg.inspectManifest(mv3Dir);
        QVERIFY(mv3Inspect.value(QStringLiteral("ok")).toBool());
        QCOMPARE(mv3Inspect.value(QStringLiteral("popupPath")).toString(), QStringLiteral("ui/popup.html"));
        QCOMPARE(mv3Inspect.value(QStringLiteral("sidePanelPath")).toString(), QStringLiteral("sidepanel/panel.html"));
        QCOMPARE(mv3Inspect.value(QStringLiteral("optionsPath")).toString(), QStringLiteral("options/index.html"));
        const QVariantList cmds = mv3Inspect.value(QStringLiteral("commands")).toList();
        QCOMPARE(cmds.size(), 2);
        QCOMPARE(cmds.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("_execute_action"));
        QCOMPARE(cmds.at(0).toMap().value(QStringLiteral("shortcut")).toString(), QStringLiteral("Ctrl+Shift+Y"));
        QCOMPARE(cmds.at(0).toMap().value(QStringLiteral("description")).toString(), QStringLiteral("Open popup"));
        QCOMPARE(cmds.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("toggle-panel"));

        const QVariantMap traversalInspect = reg.inspectManifest(traversalDir);
        QVERIFY(traversalInspect.value(QStringLiteral("ok")).toBool());
        QVERIFY(traversalInspect.value(QStringLiteral("popupPath")).toString().isEmpty());
        QVERIFY(traversalInspect.value(QStringLiteral("sidePanelPath")).toString().isEmpty());
        QVERIFY(traversalInspect.value(QStringLiteral("optionsPath")).toString().isEmpty());

        const QVariantMap mv3Install = reg.installUnpacked(mv3Dir);
        QVERIFY(mv3Install.value(QStringLiteral("ok")).toBool());
        const QString mv3Id = mv3Install.value(QStringLiteral("id")).toString();

        const QVariantMap mv2Install = reg.installUnpacked(mv2Dir);
        QVERIFY(mv2Install.value(QStringLiteral("ok")).toBool());
        const QString mv2Id = mv2Install.value(QStringLiteral("id")).toString();

        // Persistence across reload.
        ExtensionRegistry reloaded(profileDir.path(), false);
        QCOMPARE(reloaded.extensions().size(), 2);
        const QVariantMap mv3Entry = reloaded.extensions().at(0).toMap();
        QCOMPARE(mv3Entry.value(QStringLiteral("popupPath")).toString(), QStringLiteral("ui/popup.html"));
        QCOMPARE(mv3Entry.value(QStringLiteral("sidePanelPath")).toString(), QStringLiteral("sidepanel/panel.html"));
        QCOMPARE(mv3Entry.value(QStringLiteral("optionsPath")).toString(), QStringLiteral("options/index.html"));
        QCOMPARE(mv3Entry.value(QStringLiteral("commands")).toList().size(), 2);

        const QVariantMap mv2Entry = reloaded.extensions().at(1).toMap();
        QCOMPARE(mv2Entry.value(QStringLiteral("popupPath")).toString(), QStringLiteral("legacy_popup.html"));
        QCOMPARE(mv2Entry.value(QStringLiteral("optionsPath")).toString(), QStringLiteral("legacy_options.html"));

        // extensionPageUrl safety: empty when not loaded in WebEngine.
        QVERIFY(reloaded.extensionPageUrl(mv3Id, QStringLiteral("popup")).isEmpty());

        // Simulate WebEngine loadFinished with a known ID.
        reloaded.m_extensions[0].loadedInEngine = true;
        reloaded.m_extensions[0].webEngineId = QStringLiteral("abcdefghijklmnop");
        QCOMPARE(reloaded.extensionPageUrl(mv3Id, QStringLiteral("popup")),
                 QStringLiteral("chrome-extension://abcdefghijklmnop/ui/popup.html"));
        QCOMPARE(reloaded.extensionPageUrl(mv3Id, QStringLiteral("sidePanel")),
                 QStringLiteral("chrome-extension://abcdefghijklmnop/sidepanel/panel.html"));
        QCOMPARE(reloaded.extensionPageUrl(mv3Id, QStringLiteral("options")),
                 QStringLiteral("chrome-extension://abcdefghijklmnop/options/index.html"));
        QVERIFY(reloaded.extensionPageUrl(mv3Id, QStringLiteral("unknownSurface")).isEmpty());

        // Private mode always returns empty URL even if record exists.
        ExtensionRegistry privReg(profileDir.path(), true);
        QVERIFY(privReg.extensionPageUrl(mv3Id, QStringLiteral("popup")).isEmpty());

        // Disabled extension returns empty URL.
        QVERIFY(reloaded.setEnabled(mv2Id, false));
        QVERIFY(reloaded.extensionPageUrl(mv2Id, QStringLiteral("popup")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(ExtensionsTests)
#include "extensions_tests.moc"
