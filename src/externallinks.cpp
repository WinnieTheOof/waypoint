#include "externallinks.h"

#ifdef Q_OS_MACOS
#include <QCoreApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QTimer>

// Only the process holding the default profile lock owns the socket.
bool ExternalLinks::listen(const QString &path) {
    auto *server = new QLocalServer(this);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(server, &QLocalServer::newConnection, this, [this, server] {
        while (auto *peer = server->nextPendingConnection()) {
            peer->setReadBufferSize(65537);
            connect(peer, &QLocalSocket::disconnected, peer, &QObject::deleteLater);
            auto receive = [this, peer] {
                if (peer->canReadLine()) {
                    enqueue(QUrl::fromEncoded(peer->readLine().trimmed(), QUrl::StrictMode));
                    peer->disconnectFromServer();
                }
            };
            connect(peer, &QLocalSocket::readyRead, this, receive);
            QTimer::singleShot(5000, peer, &QObject::deleteLater);
            receive();
        }
    });
    QLocalServer::removeServer(path);
    if (server->listen(path))
        return true;
    qWarning() << "Cannot receive external links:" << server->errorString();
    return false;
}

// Private and named windows are separate processes. Start the regular one
// only if necessary, then retry while it acquires its lock and starts listening.
void ExternalLinks::forwardTo(const QString &path) {
    connect(this, &ExternalLinks::openRequested, this, [this, path](const QUrl &url) {
        outgoing.enqueue(url);
        if (outgoing.size() == 1)
            sendPending(path, 0);
    });
}

void ExternalLinks::sendPending(const QString &path, int attempt) {
    while (!outgoing.isEmpty()) {
        QLocalSocket socket;
        socket.connectToServer(path);
        if (!socket.waitForConnected(100)) {
            if (attempt >= 50 || (attempt == 0 && !QProcess::startDetached(QCoreApplication::applicationFilePath(), {}))) {
                qWarning("Default profile did not accept external links.");
                outgoing.clear();
                return;
            }
            QTimer::singleShot(100, this, [this, path, attempt] { sendPending(path, attempt + 1); });
            return;
        }
        const auto line = outgoing.dequeue().toEncoded() + '\n';
        if (line.size() > 65537 || socket.write(line) != line.size()
            || (socket.bytesToWrite() && !socket.waitForBytesWritten(1000)))
            qWarning("Could not forward external link.");
    }
}
#endif
