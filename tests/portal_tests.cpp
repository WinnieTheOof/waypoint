#include "portalfilepicker.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QtTest>

class FixtureFileChooser : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.FileChooser")
public:
    explicit FixtureFileChooser(const QDBusConnection &bus) : bus(bus) {}

    QStringList paths;
    bool multiple = false;
    QVariantMap lastOptions;
    QString lastMethod;

    bool respond(int index, uint response, const QStringList &urls) {
        auto signal = QDBusMessage::createSignal(paths.at(index), "org.freedesktop.portal.Request", "Response");
        signal << response << QVariantMap{{"uris", urls}};
        return bus.send(signal);
    }

public slots:
    QDBusObjectPath OpenFile(const QString &, const QString &, const QVariantMap &options, const QDBusMessage &call) {
        multiple = options.value("multiple").toBool();
        return registerRequest(options, call);
    }

    QDBusObjectPath SaveFile(const QString &, const QString &, const QVariantMap &options, const QDBusMessage &call) {
        return registerRequest(options, call);
    }

private:
    QDBusObjectPath registerRequest(const QVariantMap &options, const QDBusMessage &call) {
        auto sender = call.service().mid(1);
        sender.replace('.', '_');
        const auto path = QString("/org/freedesktop/portal/desktop/request/%1/%2")
            .arg(sender, options.value("handle_token").toString());
        paths.append(path);
        lastOptions = options;
        lastMethod = call.member();
        return QDBusObjectPath(path);
    }

    QDBusConnection bus;
};

class PortalTests : public QObject {
    Q_OBJECT

private slots:
    void nativeFilePickerUsesDesktopPortal() {
        const auto serviceName = QStringLiteral("org.freedesktop.portal.Desktop");
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "waypoint-fixture-portal");
        FixtureFileChooser service(bus);
        QVERIFY(bus.registerService(serviceName));
        QVERIFY(bus.registerObject("/org/freedesktop/portal/desktop", &service, QDBusConnection::ExportAllSlots));
        PortalFilePicker picker;
        const QSignalSpy failure(&picker, &FilePicker::failed);
        QSignalSpy selected(&picker, &FilePicker::filesSelected);
        QSignalSpy cancelled(&picker, &FilePicker::selectionCancelled);

        picker.openDocuments();
        QTRY_COMPARE(service.paths.size(), 1);
        QVERIFY(service.multiple);
        picker.openDocuments();
        QTRY_COMPARE(service.paths.size(), 2);
        QVERIFY(service.respond(0, 0, {"file:///tmp/old.pdf"}));
        QVERIFY(service.respond(1, 0, {"file:///tmp/selected.pdf", "file:///tmp/notes.md"}));
        QTRY_COMPARE(selected.size(), 1);
        QCOMPARE(selected.takeFirst().first().toStringList(),
                 (QStringList{"file:///tmp/selected.pdf", "file:///tmp/notes.md"}));
        picker.openDocuments();
        QTRY_COMPARE(service.paths.size(), 3);
        QVERIFY(service.respond(2, 1, {}));
        QTRY_COMPARE(cancelled.size(), 1);
        QCOMPARE(selected.size(), 0);

        const auto initial = QUrl::fromLocalFile("/tmp/fixture downloads");
        picker.chooseFolder(initial);
        QTRY_COMPARE(service.paths.size(), 4);
        QCOMPARE(service.lastMethod, QString("OpenFile"));
        QVERIFY(service.lastOptions.value("directory").toBool());
        QCOMPARE(service.lastOptions.value("current_folder").toByteArray(), QByteArray("/tmp/fixture downloads") + '\0');
        QVERIFY(service.respond(3, 0, {"file:///tmp/other"}));
        QTRY_COMPARE(selected.size(), 1);
        QCOMPARE(selected.takeFirst().first().toStringList(), QStringList{"file:///tmp/other"});

        picker.chooseSaveFile(QUrl::fromLocalFile("/tmp/fixture downloads/new file.txt"), initial);
        QTRY_COMPARE(service.paths.size(), 5);
        QCOMPARE(service.lastMethod, QString("SaveFile"));
        QCOMPARE(service.lastOptions.value("current_name").toString(), QString("new file.txt"));
        QCOMPARE(service.lastOptions.value("current_folder").toByteArray(), QByteArray("/tmp/fixture downloads") + '\0');
        QVERIFY(service.respond(4, 0, {"file:///tmp/saved.txt"}));
        QTRY_COMPARE(selected.size(), 1);
        QCOMPARE(selected.takeFirst().first().toStringList(), QStringList{"file:///tmp/saved.txt"});
        QVERIFY(failure.isEmpty());
    }
};

QTEST_GUILESS_MAIN(PortalTests)
#include "portal_tests.moc"
