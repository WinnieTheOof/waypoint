// Adapted from Omacut's portal file picker, copyright (c) 2026 David Heinemeier Hansson, MIT.
// https://github.com/omacom/omacut/blob/master/src/portalfilepicker.cpp
#include "portalfilepicker.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QUuid>

namespace {
const auto service = QStringLiteral("org.freedesktop.portal.Desktop");
const auto portalPath = QStringLiteral("/org/freedesktop/portal/desktop");
const auto requestInterface = QStringLiteral("org.freedesktop.portal.Request");
const auto responseSignal = QStringLiteral("Response");
}

PortalFilePicker::PortalFilePicker(QObject *parent) : FilePicker(parent) {}

PortalFilePicker::~PortalFilePicker() {
    cancel();
}

void PortalFilePicker::openDocuments() {
    cancel();
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        emit failed(tr("The XDG desktop portal file chooser is not available."));
        return;
    }

    const auto token = QStringLiteral("waypoint_") + QUuid::createUuid().toString(QUuid::Id128);
    auto sender = bus.baseService().mid(1);
    sender.replace('.', '_');
    const auto predictedPath = portalPath + "/request/" + sender + "/" + token;
    if (!subscribe(predictedPath)) {
        emit failed(tr("Could not listen for the portal file picker response."));
        return;
    }

    const QVariantMap options{{"handle_token", token}, {"modal", true}, {"multiple", true}};
    auto call = QDBusMessage::createMethodCall(service, portalPath, "org.freedesktop.portal.FileChooser", "OpenFile");
    call << QString() << tr("Attach documents to Waypoint") << options;
    const int ticket = generation;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 8000), this);
    pendingWatcher = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, ticket] {
        const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (pendingWatcher == watcher)
            pendingWatcher = nullptr;
        if (ticket != generation || pendingPath.isEmpty())
            return;
        if (reply.isError()) {
            clearPending();
            emit failed(tr("The portal file picker failed: %1").arg(reply.error().message()));
            return;
        }

        const auto actualPath = reply.value().path();
        if (actualPath != pendingPath) {
            clearPending();
            if (!subscribe(actualPath))
                emit failed(tr("Could not listen for the portal file picker response."));
        }
    });
}

void PortalFilePicker::cancel() {
    if (!pendingPath.isEmpty()) {
        QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(
            service, pendingPath, requestInterface, "Close"));
    }
    clearPending();
}

bool PortalFilePicker::subscribe(const QString &path) {
    if (path.isEmpty() || !QDBusConnection::sessionBus().connect(
            service, path, requestInterface, responseSignal, this, SLOT(handleResponse(uint,QVariantMap,QDBusMessage))))
        return false;
    pendingPath = path;
    return true;
}

void PortalFilePicker::handleResponse(uint response, const QVariantMap &results, const QDBusMessage &message) {
    if (pendingPath.isEmpty() || message.path() != pendingPath)
        return;
    clearPending();
    const auto urls = results.value("uris").toStringList();
    if (response == 0 && !urls.isEmpty())
        emit filesSelected(urls);
}

void PortalFilePicker::clearPending() {
    ++generation;
    if (pendingWatcher) {
        pendingWatcher->deleteLater();
        pendingWatcher = nullptr;
    }
    if (!pendingPath.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(
            service, pendingPath, requestInterface, responseSignal, this, SLOT(handleResponse(uint,QVariantMap,QDBusMessage)));
        pendingPath.clear();
    }
}
