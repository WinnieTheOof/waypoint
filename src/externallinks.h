#pragma once

#include <QFileOpenEvent>
#include <QObject>
#include <QQueue>
#include <QUrl>

class ExternalLinks : public QObject {
    Q_OBJECT

public:
#ifdef Q_OS_MACOS
    bool listen(const QString &path);
    void forwardTo(const QString &path);
#endif

    void enqueue(const QUrl &url) {
        if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
            || (url.scheme() != "http" && url.scheme() != "https"))
            return;
        pending.enqueue(url);
        flush();
    }

    void setReady() {
        ready = true;
        flush();
    }

signals:
    void openRequested(const QUrl &url);

protected:
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() != QEvent::FileOpen)
            return false;
        enqueue(static_cast<QFileOpenEvent *>(event)->url());
        return true;
    }

private:
#ifdef Q_OS_MACOS
    void sendPending(const QString &path, int attempt);
    QQueue<QUrl> outgoing;
#endif
    void flush() {
        while (ready && !pending.isEmpty())
            emit openRequested(pending.dequeue());
    }

    QQueue<QUrl> pending;
    bool ready = false;
};
