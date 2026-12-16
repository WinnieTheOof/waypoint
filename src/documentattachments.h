#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class Workspace;

class DocumentAttachments : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit DocumentAttachments(const Workspace &workspace, QObject *parent = nullptr);
    bool busy() const { return reading; }
    Q_INVOKABLE bool read(const QVariantList &urls);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE static QVariantMap readFile(const QUrl &url);
    Q_INVOKABLE static QVariantMap readFolder(const QUrl &folderUrl);

signals:
    void busyChanged();
    void finished(const QVariantList &results);

private:
    void readNext();
    void readPdfOutput();
    void finishPdf(bool succeeded);
    void addResult(const QUrl &url, QVariantMap result);
    void finishBatch();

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
