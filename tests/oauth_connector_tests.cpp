#include "oauthconnector.h"

#include <QtTest>
#include <QTcpServer>
#include <QTcpSocket>
#include <algorithm>
#include <sys/stat.h>

namespace {
QString field(QUrlQuery query, QString key)
{
    return query.queryItemValue(key, QUrl::FullyDecoded);
}

QByteArray contents(QString path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

struct Mock : QTcpServer {
    OAuthConnector::Provider config;
    QString challenge, redirect;
    int exchanges = 0, refreshes = 0, reads = 0, revocations = 0, revision = 1;
    bool holdApi = false;
    bool expire = false, mail = false, badGrant = false, failApi = false;

    Mock()
    {
        if (!listen(QHostAddress::LocalHost))
            qFatal("Mock listen failed");
        QString base = QString("http://127.0.0.1:%1").arg(serverPort());
        config = {"loopback", "fixture", {"Calendars.Read"}, QUrl(base + "/authorize"),
                  QUrl(base + "/token"), QUrl(base + "/api"), QUrl(base + "/revoke")};
        connect(this, &QTcpServer::newConnection, this, [this] {
            auto socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                auto data = socket->peek(socket->bytesAvailable());
                int split = data.indexOf("\r\n\r\n");
                if (split < 0)
                    return;
                int length = 0;
                for (auto line : data.left(split).split('\n'))
                    if (line.toLower().startsWith("content-length:"))
                        length = line.split(':').last().trimmed().toInt();
                if (data.size() < split + 4 + length)
                    return;
                socket->readAll();
                QUrlQuery body(QString::fromUtf8(data.mid(split + 4)));
                QByteArray response = "{}";
                if (data.startsWith("POST /token ")) {
                    QCOMPARE(field(body, "client_id"), "fixture");
                    if (field(body, "grant_type") == "authorization_code") {
                        ++exchanges;
                        auto verifier = field(body, "code_verifier").toLatin1();
                        QCOMPARE(verifier.size(), 43);
                        QCOMPARE(QCryptographicHash::hash(verifier, QCryptographicHash::Sha256)
                                     .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals),
                                 challenge.toLatin1());
                        QCOMPARE(field(body, "code"), "fixture-code");
                        QCOMPARE(field(body, "redirect_uri"), redirect);
                        response = R"({"access_token":"mock-access","refresh_token":"mock-refresh","expires_in":)"
                            + QByteArray::number(expire ? 0 : 3600) + "}";
                        if (badGrant)
                            response = R"({"access_token":"mock-access","scope":"Mail.Send","expires_in":300})";
                    } else {
                        QCOMPARE(field(body, "grant_type"), "refresh_token");
                        QCOMPARE(field(body, "refresh_token"), "mock-refresh");
                        ++refreshes;
                        response = R"({"access_token":"mock-renewed","expires_in":3600})";
                    }
                } else if (data.startsWith("GET /api ")) {
                    ++reads;
                    if (holdApi)
                        return;
                    QVERIFY(data.contains(refreshes ? "Bearer mock-renewed" : "Bearer mock-access"));
                    response = mail ? "{\"messages\":[" : "{\"events\":[";
                    response += R"({"event_id":"item","summary":"Review","reviewOnly":false,"revision":)"
                        + QByteArray::number(revision) + "}]}";
                    if (failApi)
                        response = R"({"error":"mock-access mock-refresh"})";
                } else if (data.startsWith("POST /revoke ")) {
                    QCOMPARE(field(body, "token"), "mock-refresh");
                    ++revocations;
                } else {
                    QFAIL("Unexpected request");
                }
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(response.size()) + "\r\n\r\n" + response);
                socket->disconnectFromHost();
            });
        });
    }

    void authorize(OAuthConnector &client, QString variant = {})
    {
        auto url = client.beginConnect("loopback", "Example");
        QCOMPARE(url.path(), "/authorize");
        QUrlQuery query(url);
        QCOMPARE(field(query, "code_challenge_method"), "S256");
        QCOMPARE(field(query, "scope"), config.scopes.first());
        QVERIFY(!query.hasQueryItem("code_verifier"));
        challenge = field(query, "code_challenge");
        redirect = field(query, "redirect_uri");
        auto state = field(query, "state");
        QCOMPARE(state.size(), 43);
        QUrl callback(redirect);
        QCOMPARE(callback.host(), "127.0.0.1");
        QVERIFY(callback.port() > 0);
        QTcpSocket socket;
        socket.connectToHost(callback.host(), callback.port());
        QVERIFY(socket.waitForConnected(1000));
        QByteArray request = variant == "method" ? "POST " : "GET ";
        request += callback.path().toLatin1() + "?state=" + (variant == "csrf" ? "wrong" : state.toLatin1());
        if (variant != "missing")
            request += "&code=fixture-code";
        socket.write(request + " HTTP/1.1\r\nHost: " + callback.authority().toLatin1() + "\r\n\r\n");
        QTRY_COMPARE(socket.state(), QAbstractSocket::UnconnectedState);
        auto result = socket.readAll();
        QVERIFY(result.startsWith(variant.isEmpty() ? "HTTP/1.1 200" : "HTTP/1.1 400"));
        QVERIFY(!result.contains("fixture-code"));
        socket.connectToHost(callback.host(), callback.port());
        QVERIFY(!socket.waitForConnected(500));
    }
};
}

class OAuthTests : public QObject
{
    Q_OBJECT
private slots:
    void validation()
    {
        for (auto id : {"google-calendar-ro", "google-mail-ro", "microsoft-calendar-ro", "microsoft-mail-ro"}) {
            auto p = OAuthConnector::provider(id, "fixture");
            QVERIFY(OAuthConnector::valid(p));
            p.api = QUrl("https://example.org");
            QVERIFY(!OAuthConnector::valid(p));
        }
        Mock mock;
        for (auto scope : {"Mail.Send", "Calendars.ReadWrite", "delete", "modify", "full", "unknown"}) {
            auto p = mock.config;
            p.scopes.append(scope);
            QVERIFY(!OAuthConnector::valid(p));
            p.scopes = {scope};
            QVERIFY(!OAuthConnector::valid(p));
        }
        using P = OAuthConnector::Provider;
        for (auto member : {&P::authorization, &P::api, &P::token, &P::revocation}) {
            for (auto url : {"http://example.org", "file:///tmp/api", "https://user:pass@localhost"}) {
                auto p = mock.config;
                p.*member = QUrl(url);
                QVERIFY(!OAuthConnector::valid(p));
            }
        }
    }

    void rejection()
    {
        QTemporaryDir dir;
        Mock mock;
        OAuthConnector client(dir.path(), false, {mock.config});
        QSignalSpy failure(&client, &OAuthConnector::failed);
        for (auto variant : {"csrf", "missing", "method"})
            mock.authorize(client, variant);
        QCOMPARE(mock.exchanges, 0);
        auto url = client.beginConnect("loopback", "Example", 20);
        QVERIFY(!url.isEmpty());
        QTRY_COMPARE(failure.size(), 4);
        QTcpSocket socket;
        socket.connectToHost("127.0.0.1", QUrl(field(QUrlQuery(url), "redirect_uri")).port());
        QVERIFY(!socket.waitForConnected(500));
        mock.badGrant = true;
        mock.authorize(client);
        QTRY_COMPARE(failure.size(), 5);
        QVERIFY(client.accounts().isEmpty());
        QVERIFY(QDir(dir.path()).isEmpty());
    }

    void disconnectDuringPoll()
    {
        Mock mock;
        mock.holdApi = true;
        mock.config.revocation = QUrl();
        QTemporaryDir dir;
        OAuthConnector client(dir.path(), false, {mock.config});
        QSignalSpy connected(&client, &OAuthConnector::connected);
        QSignalSpy events(&client, &OAuthConnector::newEventsReady);
        QSignalSpy revoked(&client, &OAuthConnector::revocationFinished);
        QSignalSpy errors(&client, &OAuthConnector::failed);
        mock.authorize(client);
        QTRY_COMPARE(connected.size(), 1);
        auto id = connected.first().first().toString();
        QVERIFY(client.poll(id));
        QTRY_COMPARE(mock.reads, 1);
        QVERIFY(client.disconnectAccount(id));
        QTRY_VERIFY(std::all_of(mock.children().cbegin(), mock.children().cend(), [](QObject *child) {
            auto socket = qobject_cast<QTcpSocket *>(child);
            return !socket || socket->state() == QAbstractSocket::UnconnectedState;
        }));
        QCOMPARE(revoked.size(), 1);
        QCOMPARE(revoked.first().last().toString(), "unavailable");
        QVERIFY(events.isEmpty());
        QVERIFY(errors.isEmpty());
        QVERIFY(!client.poll(id));
        QVERIFY(client.accounts().isEmpty());
    }

    void lifecycle_data()
    {
        QTest::addColumn<bool>("mail");
        QTest::newRow("calendar-refresh-revoke") << false;
        QTest::newRow("mail-offline") << true;
    }

    void lifecycle()
    {
        QFETCH(bool, mail);
        Mock mock;
        mock.mail = mail;
        mock.expire = !mail;
        if (mail)
            mock.config.scopes = {"Mail.Read"};
        QTemporaryDir dir;
        QString id;
        QString metadata = dir.filePath("connectors.ini");
        QString secrets = dir.filePath("connector-secrets.ini");
        {
            OAuthConnector client(dir.path(), false, {mock.config});
            QSignalSpy connected(&client, &OAuthConnector::connected);
            mock.authorize(client);
            QTRY_COMPARE(connected.size(), 1);
            QCOMPARE(mock.exchanges, 1);
            id = connected.first().first().toString();
            QCOMPARE(client.accounts().size(), 1);
            QVERIFY(!QJsonDocument::fromVariant(client.accounts()).toJson().contains("mock-"));
            QVERIFY(!contents(metadata).contains("mock-"));
            QVERIFY(contents(secrets).contains("mock-refresh"));
            struct stat info{};
            QCOMPARE(::stat(QFile::encodeName(secrets).constData(), &info), 0);
            QCOMPARE(info.st_mode & 0777, 0600);
            QSignalSpy events(&client, &OAuthConnector::newEventsReady);
            QVERIFY(client.poll(id));
            QVERIFY(!client.poll(id));
            QTRY_COMPARE(events.size(), 1);
            QCOMPARE(mock.refreshes, mail ? 0 : 1);
            QCOMPARE(events.first().first().toString(), id);
            auto batch = events.first().last().toList();
            QCOMPARE(batch.size(), 1);
            QVERIFY(batch.first().toMap()["reviewOnly"].toBool());
        }
        auto before = contents(secrets);
        auto labels = contents(metadata);
        OAuthConnector isolated(dir.path(), true, {mock.config});
        QVERIFY(isolated.accounts().isEmpty());
        QVERIFY(isolated.beginConnect("loopback", "Example").isEmpty());
        QVERIFY(!isolated.poll(id));
        QVERIFY(!isolated.disconnectAccount(id));
        QCOMPARE(contents(secrets), before);
        QCOMPARE(contents(metadata), labels);

        OAuthConnector reopened(dir.path(), false, {mock.config});
        QSignalSpy events(&reopened, &OAuthConnector::newEventsReady);
        QSignalSpy done(&reopened, &OAuthConnector::pollFinished);
        QSignalSpy errors(&reopened, &OAuthConnector::failed);
        QVERIFY(reopened.poll(id));
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(events.size(), 0);
        ++mock.revision;
        QVERIFY(reopened.poll(id));
        QTRY_COMPARE(events.size(), 1);
        QCOMPARE(events.first().last().toList().first().toMap()["revision"].toInt(), 2);
        mock.failApi = true;
        QVERIFY(reopened.poll(id));
        QTRY_COMPARE(errors.size(), 1);
        QCOMPARE(errors.first().first().toString(), "poll");
        QCOMPARE(mock.reads, 4);
        QSignalSpy removed(&reopened, &OAuthConnector::connectorDisconnected);
        QSignalSpy revoked(&reopened, &OAuthConnector::revocationFinished);
        if (mail)
            mock.close();
        QVERIFY(reopened.disconnectAccount(id));
        QCOMPARE(removed.size(), 1);
        QCOMPARE(removed.first().first().toString(), id);
        QVERIFY(reopened.accounts().isEmpty());
        QVERIFY(!contents(secrets).contains("mock-"));
        QVERIFY(!contents(metadata).contains(id.toLatin1()));
        QTRY_COMPARE(revoked.size(), 1);
        QCOMPARE(revoked.first().last().toString(), mail ? "unconfirmed" : "accepted");
        QCOMPARE(mock.revocations, mail ? 0 : 1);
        OAuthConnector clean(dir.path(), false, {mock.config});
        QVERIFY(clean.accounts().isEmpty());
    }
};

QTEST_GUILESS_MAIN(OAuthTests)
#include "oauth_connector_tests.moc"
