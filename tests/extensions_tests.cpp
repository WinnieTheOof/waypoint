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
};

QTEST_GUILESS_MAIN(ExtensionsTests)
#include "extensions_tests.moc"
