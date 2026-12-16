#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

QVariantMap normalizeModelOptions(const QVariantMap &options);

class CodexCatalog : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList models READ models NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)

public:
    explicit CodexCatalog(QObject *parent = nullptr);
    ~CodexCatalog() override;
    QVariantList models() const { return available; }
    bool busy() const { return process.state() != QProcess::NotRunning; }
    QString notice() const { return status; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString defaultModelId() const;
    Q_INVOKABLE QVariantMap modelInfo(const QString &modelId) const;
    Q_INVOKABLE QVariantList effortsForModel(const QString &modelId) const;
    Q_INVOKABLE QVariantMap resolveSelection(const QVariantMap &saved) const;
    void setTimeoutMs(int milliseconds);

signals:
    void changed();

private:
    QTemporaryDir directory;
    QProcess process;
    QTimer timeout;
    QByteArray incoming;
    QVariantList available;
    QVariantList discovered;
    QSet<QString> modelIds;
    QSet<QString> cursors;
    QString status;
    int pendingId = 0;
    int timeoutMs = 15000;

    void send(const QJsonObject &message);
    void requestModels(const QString &cursor = {});
    void readReplies();
    void receive(const QJsonObject &reply);
    void finish(const QString &notice);
};
