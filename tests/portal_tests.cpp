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

    bool respond(int index, uint response, const QStringList &urls) {
        auto signal = QDBusMessage::createSignal(paths.at(index), "org.freedesktop.portal.Request", "Response");
        signal << response << QVariantMap{{"uris", urls}};
        return bus.send(signal);
    }

public slots:
    QDBusObjectPath OpenFile(const QString &, const QString &, const QVariantMap &options, const QDBusMessage &call) {
        auto sender = call.service().mid(1);
        sender.replace('.', '_');
        const auto path = QString("/org/freedesktop/portal/desktop/request/%1/%2")
            .arg(sender, options.value("handle_token").toString());
        paths.append(path);
        multiple = options.value("multiple").toBool();
        return QDBusObjectPath(path);
    }

private:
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
        QCoreApplication::processEvents();
        QCOMPARE(selected.size(), 0);
        QVERIFY(failure.isEmpty());
    }
};

QTEST_GUILESS_MAIN(PortalTests)
#include "portal_tests.moc"
