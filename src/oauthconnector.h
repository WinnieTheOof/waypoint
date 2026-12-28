#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QUrl>
#include <functional>

class OAuthConnector final : public QObject
{
    Q_OBJECT
public:
    struct Provider {
        QString id, clientId;
        QStringList scopes;
        QUrl authorization, token, api, revocation;
    };

    static Provider provider(const QString &id, const QString &clientId);
    static bool valid(const Provider &provider);

    // Supply trusted public client configuration again when reopening the profile.
    OAuthConnector(QString directory, bool privateMode, QList<Provider> providers,
                   QObject *parent = nullptr);
    QVariantList accounts() const;
    QUrl beginConnect(const QString &providerId, const QString &accountLabel,
                      int timeoutMs = 120000);
    bool poll(const QString &connectorId);
    bool disconnectAccount(const QString &connectorId);

signals:
    void connected(QString connectorId);
    void failed(QString operation);
    void newEventsReady(QString connectorId, QVariantList events);
    void pollFinished(QString connectorId);
    void connectorDisconnected(QString connectorId);
    void revocationFinished(QString connectorId, QString status);

private:
    struct Account {
        QJsonObject metadata;
        QJsonObject secrets;
    };
    QNetworkReply *request(QUrl url, QByteArray body, QByteArray bearer,
                 std::function<void(bool, QJsonObject)> done);
    void exchange(QString id, Account account, QByteArray body, bool refresh);
    void fetch(QString id);
    bool save(QString id, const Account &account);
    void finishPoll(QString id, bool ok);

    QString directory;
    QHash<QString, Provider> providers;
    QHash<QString, Account> records;
    QHash<QString, QPointer<QNetworkReply>> polling;
    bool connecting = false;
    QNetworkAccessManager network;
};
