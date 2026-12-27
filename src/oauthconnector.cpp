#include "oauthconnector.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkProxy>
#include <QRandomGenerator>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>

namespace {
const QString calendar = "https://www.googleapis.com/auth/calendar.readonly";
const QString mail = "https://www.googleapis.com/auth/gmail.readonly";
const QStringList allowed{calendar, mail, "Calendars.Read", "Mail.Read"};

bool endpoint(const QUrl &url, bool mock)
{
    if (!url.isValid() || url.host().isEmpty() || url.authority().contains('@')
        || url.hasFragment() || url.hasQuery() || url.port() == 0)
        return false;
    if (mock && url.host() != "127.0.0.1" && url.host() != "localhost")
        return false;
    return url.scheme() == "https" || (mock && url.scheme() == "http");
}

QByteArray encode(QByteArray bytes)
{
    return bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QByteArray nonce()
{
    quint32 words[8];
    QRandomGenerator::system()->fillRange(words);
    return encode(QByteArray(reinterpret_cast<const char *>(words), sizeof words));
}

QByteArray form(const QList<QPair<QString, QString>> &fields)
{
    QByteArrayList pairs;
    for (const auto &field : fields)
        pairs << QUrl::toPercentEncoding(field.first) + '=' + QUrl::toPercentEncoding(field.second);
    return pairs.join('&');
}

bool store(const QString &path, QString id, QJsonObject value)
{
    QFile file(path);
    const auto owner = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    if (QFileInfo(path).isSymLink())
        return false;
    if (!file.exists() && !file.open(QIODevice::WriteOnly | QIODevice::NewOnly, owner))
        return false;
    file.close();
    if (!file.setPermissions(owner))
        return false;
    QSettings settings(path, QSettings::IniFormat);
    if (value.isEmpty())
        settings.remove(id);
    else
        settings.setValue(id, QJsonDocument(value).toJson(QJsonDocument::Compact));
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QJsonObject readRecord(QSettings &settings, const QString &id)
{
    return QJsonDocument::fromJson(settings.value(id).toByteArray()).object();
}
}

OAuthConnector::Provider OAuthConnector::provider(const QString &id, const QString &clientId)
{
    if (id == "google-calendar-ro" || id == "google-mail-ro")
        return {id, clientId, {id == "google-calendar-ro" ? calendar : mail},
                QUrl("https://accounts.google.com/o/oauth2/v2/auth"),
                QUrl("https://oauth2.googleapis.com/token"),
                QUrl(id == "google-calendar-ro"
                     ? "https://www.googleapis.com/calendar/v3/calendars/primary/events"
                     : "https://gmail.googleapis.com/gmail/v1/users/me/messages"),
                QUrl("https://oauth2.googleapis.com/revoke")};
    if (id == "microsoft-calendar-ro" || id == "microsoft-mail-ro")
        return {id, clientId, {id == "microsoft-calendar-ro" ? "Calendars.Read" : "Mail.Read"},
                QUrl("https://login.microsoftonline.com/common/oauth2/v2.0/authorize"),
                QUrl("https://login.microsoftonline.com/common/oauth2/v2.0/token"),
                QUrl(id == "microsoft-calendar-ro" ? "https://graph.microsoft.com/v1.0/me/events"
                                                   : "https://graph.microsoft.com/v1.0/me/messages"), {}};
    return {};
}

bool OAuthConnector::valid(const Provider &p)
{
    const bool mock = p.id == "loopback";
    if (p.clientId.trimmed().isEmpty() || p.scopes.size() != 1 || !allowed.contains(p.scopes.first())
        || !endpoint(p.authorization, mock) || !endpoint(p.token, mock) || !endpoint(p.api, mock)
        || (!p.revocation.isEmpty() && !endpoint(p.revocation, mock)))
        return false;
    const auto expected = provider(p.id, p.clientId);
    return mock || (p.scopes == expected.scopes && p.authorization == expected.authorization
                    && p.token == expected.token && p.api == expected.api
                    && p.revocation == expected.revocation);
}

OAuthConnector::OAuthConnector(QString path, bool privateMode, QList<Provider> configs, QObject *parent)
    : QObject(parent), directory(path)
{
    if (privateMode || path.isEmpty())
        return;
    if (configs.size() == 1 && configs.first().id == "loopback")
        network.setProxy(QNetworkProxy::NoProxy);
    for (const auto &p : configs)
        if (valid(p))
            providers.insert(p.id, p);
    QSettings metadata(path + "/connectors.ini", QSettings::IniFormat);
    QSettings tokens(path + "/connector-secrets.ini", QSettings::IniFormat);
    for (const QString &id : metadata.childKeys()) {
        auto m = readRecord(metadata, id);
        auto s = readRecord(tokens, id);
        auto p = providers.value(m["provider"].toString());
        if (!p.id.isEmpty() && m["id"] == id && !s["access_token"].toString().isEmpty()
            && m["scopes"].toArray() == QJsonArray::fromStringList(p.scopes)
            && s["client_id"] == p.clientId && s["issuer"] == p.authorization.toString()
            && s["tokenUrl"] == p.token.toString() && s["apiUrl"] == p.api.toString()
            && s["revocationUrl"] == p.revocation.toString())
            records.insert(id, {m, s});
    }
}

QVariantList OAuthConnector::accounts() const
{
    QVariantList result;
    for (const auto &a : records) {
        QVariantMap status;
        for (auto key : {"id", "provider", "accountLabel", "scopes", "connectedAt"})
            status.insert(key, a.metadata[key].toVariant());
        result.append(status);
    }
    return result;
}

QUrl OAuthConnector::beginConnect(const QString &providerId, const QString &label, int timeoutMs)
{
    if (connecting || !providers.contains(providerId) || timeoutMs <= 0)
        return {};
    auto server = new QTcpServer(this);
    if (!server->listen(QHostAddress::LocalHost, 0)) {
        delete server;
        return {};
    }
    connecting = true;
    const auto p = providers.value(providerId);
    const QString redirect = QString("http://127.0.0.1:%1/callback").arg(server->serverPort());
    const QString state = nonce();
    const auto verifier = nonce();
    const auto challenge = encode(QCryptographicHash::hash(verifier, QCryptographicHash::Sha256));
    QTimer::singleShot(timeoutMs, server, [this, server] {
        if (server->isListening()) {
            server->close();
            server->deleteLater();
            connecting = false;
            emit failed("timeout");
        }
    });
    connect(server, &QTcpServer::newConnection, server, [=] {
        auto socket = server->nextPendingConnection();
        socket->setReadBufferSize(16384);
        connect(socket, &QTcpSocket::readyRead, server, [=] {
            if (!server->isListening())
                return;
            auto data = socket->peek(16384);
            if (!data.contains("\r\n\r\n") && data.size() < 16384)
                return;
            server->close();
            server->deleteLater();
            auto parts = data.left(data.indexOf("\r\n")).split(' ');
            QUrl target = QUrl::fromEncoded(parts.value(1), QUrl::StrictMode);
            QUrlQuery query(target);
            auto codes = query.allQueryItemValues("code", QUrl::FullyDecoded);
            bool ok = data.contains("\r\n\r\n") && parts.size() == 3 && parts.first() == "GET"
                && parts.last().startsWith("HTTP/1.") && target.isValid() && target.isRelative()
                && parts[1].startsWith("/callback?") && !target.hasFragment()
                && !query.hasQueryItem("error") && query.allQueryItemValues("state") == QStringList{state}
                && codes.size() == 1 && !codes.first().trimmed().isEmpty();
            socket->setParent(this);
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            socket->write(ok ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 400 Bad Request\r\n");
            socket->write("Content-Type: text/html\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n"
                          "<!doctype html><title>Waypoint</title>");
            socket->write(ok ? "Response received. Return to Waypoint." : "Authorization rejected.");
            socket->disconnectFromHost();
            if (!ok) {
                connecting = false;
                emit failed("callback");
                return;
            }
            QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            Account a;
            a.metadata = {{"id", id}, {"accountLabel", label}, {"provider", p.id},
                          {"scopes", QJsonArray::fromStringList(p.scopes)},
                          {"connectedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                          {"eventRevisions", QJsonObject{}}};
            exchange(id, a, form({{"grant_type", "authorization_code"}, {"client_id", p.clientId},
                                  {"redirect_uri", redirect}, {"code", codes.first()},
                                  {"code_verifier", verifier}}), false);
        });
    });
    auto url = p.authorization;
    url.setQuery(form({{"client_id", p.clientId}, {"redirect_uri", redirect}, {"response_type", "code"},
                       {"scope", p.scopes.first()}, {"state", state}, {"code_challenge", challenge},
                       {"code_challenge_method", "S256"}}));
    return url;
}

QNetworkReply *OAuthConnector::request(QUrl url, QByteArray body, QByteArray bearer,
                             std::function<void(bool, QJsonObject)> done)
{
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    if (!bearer.isEmpty())
        req.setRawHeader("Authorization", "Bearer " + bearer);
    else
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    auto reply = bearer.isEmpty() ? network.post(req, body) : network.get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool ok = reply->error() == QNetworkReply::NoError && status >= 200 && status < 300;
        auto json = ok ? QJsonDocument::fromJson(reply->readAll()).object() : QJsonObject{};
        done(ok && !json.contains("error"), json);
    });
    return reply;
}

bool OAuthConnector::save(QString id, const Account &a)
{
    if (!QDir().mkpath(directory))
        return false;
    bool tokens = store(directory + "/connector-secrets.ini", id, a.secrets);
    if (!tokens && !a.metadata.isEmpty())
        return false;
    return store(directory + "/connectors.ini", id, a.metadata) && tokens;
}

void OAuthConnector::exchange(QString id, Account a, QByteArray body, bool refresh)
{
    auto p = providers.value(a.metadata["provider"].toString());
    auto reply = request(p.token, body, {}, [=](bool ok, QJsonObject json) mutable {
        if (refresh && !records.contains(id))
            return;
        if (!refresh)
            connecting = false;
        QString access = json["access_token"].toString();
        auto lifetime = json["expires_in"].toInt(-1);
        ok = ok && !access.isEmpty() && !access.contains('\r') && !access.contains('\n')
            && lifetime >= 0 && (!json.contains("scope") || json["scope"] == p.scopes.first())
            && json["token_type"].toString("Bearer").compare("Bearer", Qt::CaseInsensitive) == 0;
        if (ok) {
            a.secrets["client_id"] = p.clientId;
            a.secrets["issuer"] = p.authorization.toString();
            a.secrets["tokenUrl"] = p.token.toString();
            a.secrets["apiUrl"] = p.api.toString();
            a.secrets["revocationUrl"] = p.revocation.toString();
            a.secrets["access_token"] = access;
            a.secrets["expires_at"] = QDateTime::currentSecsSinceEpoch() + lifetime;
            if (!json["refresh_token"].toString().isEmpty())
                a.secrets["refresh_token"] = json["refresh_token"];
            ok = save(id, a);
            if (!ok && !refresh)
                save(id, {});
        }
        if (!ok) {
            if (refresh)
                finishPoll(id, false);
            else
                emit failed("token exchange");
            return;
        }
        records.insert(id, a);
        if (refresh)
            fetch(id);
        else
            emit connected(id);
    });
    if (refresh)
        polling[id] = reply;
}

bool OAuthConnector::poll(const QString &id)
{
    if (!records.contains(id) || polling.contains(id))
        return false;
    auto a = records.value(id);
    auto p = providers.value(a.metadata["provider"].toString());
    polling.insert(id, nullptr);
    if (a.secrets["expires_at"].toInteger() <= QDateTime::currentSecsSinceEpoch()) {
        auto refresh = a.secrets["refresh_token"].toString();
        if (refresh.isEmpty())
            finishPoll(id, false);
        else
            exchange(id, a, form({{"client_id", p.clientId}, {"grant_type", "refresh_token"},
                                  {"refresh_token", refresh}}), true);
    } else {
        fetch(id);
    }
    return true;
}

void OAuthConnector::finishPoll(QString id, bool ok)
{
    polling.remove(id);
    if (!ok)
        emit failed("poll");
    emit pollFinished(id);
}

void OAuthConnector::fetch(QString id)
{
    auto a = records.value(id);
    auto p = providers.value(a.metadata["provider"].toString());
    polling[id] = request(p.api, {}, a.secrets["access_token"].toString().toUtf8(),
            [=](bool ok, QJsonObject json) mutable {
        if (!records.contains(id))
            return;
        auto items = json.value("items");
        for (auto key : {"events", "messages", "value"})
            if (json.contains(key))
                items = json.value(key);
        auto revisions = a.metadata["eventRevisions"].toObject();
        QVariantList batch;
        for (auto item : items.toArray()) {
            auto obj = item.toObject();
            auto key = obj["event_id"].toString(obj["id"].toString());
            auto rev = obj.value("revision");
            if (rev.isUndefined())
                rev = obj.value("etag");
            if (rev.isUndefined())
                rev = obj.value("@odata.etag");
            if (key.isEmpty() || (!rev.isDouble() && rev.toString().isEmpty())) {
                ok = false;
                break;
            }
            auto previous = revisions.value(key);
            if (previous == rev || (previous.isDouble() && rev.isDouble()
                                    && previous.toInteger() >= rev.toInteger()))
                continue;
            revisions[key] = rev;
            batch.append(QVariantMap{{"event_id", key}, {"revision", rev.toVariant()},
                                     {"summary", obj["summary"].toString(obj["subject"].toString())},
                                     {"reviewOnly", true}});
        }
        if (!ok || !items.isArray()) {
            finishPoll(id, false);
            return;
        }
        if (!batch.isEmpty()) {
            a.metadata["eventRevisions"] = revisions;
            if (!store(directory + "/connectors.ini", id, a.metadata)) {
                finishPoll(id, false);
                return;
            }
            records[id] = a;
            emit newEventsReady(id, batch);
            if (!records.contains(id))
                return;
        }
        finishPoll(id, true);
    });
}

bool OAuthConnector::disconnectAccount(const QString &id)
{
    if (!records.contains(id))
        return false;
    auto a = records.take(id);
    if (auto pending = polling.take(id))
        pending->abort();
    auto p = providers.value(a.metadata["provider"].toString());
    bool wiped = save(id, {});
    emit connectorDisconnected(id);
    if (!wiped)
        emit failed("local cleanup");
    if (p.revocation.isEmpty()) {
        emit revocationFinished(id, "unavailable");
    } else {
        auto token = a.secrets["refresh_token"].toString(a.secrets["access_token"].toString());
        request(p.revocation, form({{"token", token}, {"client_id", p.clientId}}), {},
                [this, id](bool ok, QJsonObject) {
            emit revocationFinished(id, ok ? "accepted" : "unconfirmed");
        });
    }
    return wiped;
}
