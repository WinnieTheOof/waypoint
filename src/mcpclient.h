#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

class McpClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList servers READ servers NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)

public:
    explicit McpClient(const QString &profileDirectory = {}, bool privateMode = false, QObject *parent = nullptr);

    QVariantList servers() const;
    bool busy() const { return m_activeRequests > 0; }
    QString lastError() const { return m_lastError; }
    bool privateMode() const { return m_privateMode; }

    Q_INVOKABLE QVariantMap addServer(const QString &name, const QString &endpointUrl,
                                      const QString &authHeaderName = {}, const QString &authToken = {});
    Q_INVOKABLE bool removeServer(const QString &serverId);
    Q_INVOKABLE bool setServerEnabled(const QString &serverId, bool enabled);
    Q_INVOKABLE bool setToolPermission(const QString &serverId, const QString &toolName, const QString &decision);
    Q_INVOKABLE QString toolPermission(const QString &serverId, const QString &toolName) const;

    Q_INVOKABLE void discoverTools(const QString &serverId);
    Q_INVOKABLE void callTool(const QString &serverId, const QString &toolName,
                              const QVariantMap &arguments = {}, bool approved = false);
    Q_INVOKABLE QVariantList allTools() const;
    Q_INVOKABLE void reset();

    static bool isAllowedEndpoint(const QString &rawUrl, QUrl *normalized = nullptr);

signals:
    void changed();
    void discoveryFinished(const QString &serverId, bool ok, const QString &message);
    void toolCallFinished(const QString &serverId, const QString &toolName, bool ok, const QString &output);

private:
    struct ServerRecord {
        QString id;
        QString name;
        QString endpoint;
        QString authHeaderName;
        QString authToken;
        bool enabled = true;
        QString status;
        QVariantList tools;
        QVariantMap permissions;
    };

    void loadFromDisk();
    void persist() const;
    int findServerIndex(const QString &serverId) const;
    void postJsonRpc(const ServerRecord &server, const QString &method, const QVariantMap &params,
                     std::function<void(bool, const QVariantMap &, const QString &)> callback);

    QString m_settingsPath;
    bool m_privateMode = false;
    QList<ServerRecord> m_servers;
    QNetworkAccessManager m_network;
    int m_activeRequests = 0;
    int m_nextRpcId = 1;
    QString m_lastError;
};
