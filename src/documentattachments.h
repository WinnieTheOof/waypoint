#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

class Workspace;

class DocumentAttachments : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit DocumentAttachments(const Workspace &workspace, QObject *parent = nullptr);
    bool busy() const { return reading; }
    Q_INVOKABLE bool read(const QVariantList &urls);
    Q_INVOKABLE void cancel();

signals:
    void busyChanged();
    void finished(const QVariantList &results);

private:
    void readNext();
    void readPdfOutput();
    void finishPdf(bool succeeded);
    void addResult(const QUrl &url, QVariantMap result);
    void finishBatch();

    const Workspace &workspace;
    QProcess pdf;
    QTimer timeout;
    QList<QUrl> pending;
    QVariantList results;
    QUrl pdfUrl;
    QByteArray extracted;
    bool reading = false;
    bool cancelled = false;
    bool capped = false;
    bool timedOut = false;
};
