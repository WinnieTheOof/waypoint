#include "libraryprojects.h"
#include "mcpclient.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <QtTest>

class McpProjectsTests : public QObject {
    Q_OBJECT

private slots:
    void stdioPermissionsPersistenceAndIsolation() {
        QTemporaryDir dir;
        const QString python = QStandardPaths::findExecutable("python3");
        QVERIFY(!python.isEmpty());
        const auto old = qgetenv("WAYPOINT_TEST_SECRET");
        const auto restore = qScopeGuard([old] {
            if (old.isNull()) qunsetenv("WAYPOINT_TEST_SECRET");
            else qputenv("WAYPOINT_TEST_SECRET", old);
        });
        qputenv("WAYPOINT_TEST_SECRET", "hidden");
        const QStringList args{"-u", "-c", R"PY(
import sys,os,json
stage = 0
for line in sys.stdin:
    r = json.loads(line)
    assert r['jsonrpc'] == '2.0'
    m = r['method']
    if stage == 0:
        assert m == 'initialize'
        stage = 1
        result = {}
    elif stage == 1:
        assert m == 'notifications/initialized' and 'id' not in r
        stage = 2
        continue
    elif m == 'tools/list':
        result = {'tools':[{'name':'echo'}]}
    else:
        assert m == 'tools/call' and r['params']['name']=='echo'
        assert 'WAYPOINT_TEST_SECRET' not in os.environ
        result = {'content':[{'text':os.environ['EXPLICIT']+sys.argv[1]}]}
    print(json.dumps({'jsonrpc':'2.0','id':r['id'],'result':result}))
)PY", " $HOME; x"};
        McpClient client(dir.path());
        QVERIFY(!client.addLocalServer("test", python, args, {}).value("ok").toBool());
        QVERIFY(!client.addLocalServer("test", " ", {}, {}, true).value("ok").toBool());
        const auto id = client.addLocalServer("test", python, args, {{"EXPLICIT","yes"}}, true).value("id").toString();
        QVERIFY(!id.isEmpty());
        QSignalSpy discovery(&client, &McpClient::discoveryFinished);
        client.discoverTools(id);
        QTRY_COMPARE(discovery.size(), 1);
        QVERIFY(discovery.first()[1].toBool());
        QCOMPARE(client.allTools().size(), 1);
        QSignalSpy calls(&client, &McpClient::toolCallFinished);
        client.callTool(id, "echo");
        QVERIFY(!calls.takeFirst()[2].toBool());
        client.callTool(id, "echo", {}, true);
        QTRY_COMPARE(calls.size(), 1);
        QCOMPARE(calls.takeFirst()[3].toString(), "yes $HOME; x");
        QVERIFY(client.setToolPermission(id, "echo", "block"));
        client.callTool(id, "echo", {}, true);
        QVERIFY(!calls.takeFirst()[2].toBool());
        QVERIFY(client.setToolPermission(id, "echo", "allow"));
        McpClient reload(dir.path());
        QCOMPARE(reload.servers().first().toMap().value("transport").toString(), "stdio");
        QSignalSpy again(&reload, &McpClient::toolCallFinished);
        reload.callTool(id, "echo");
        QTRY_COMPARE(again.size(), 1);
        QCOMPARE(again.first()[3].toString(), "yes $HOME; x");
        McpClient priv(dir.path(), true);
        QVERIFY(priv.servers().isEmpty());
        QVERIFY(!priv.addLocalServer("test", python, args, {}, true).value("ok").toBool());
        QVERIFY(reload.setServerEnabled(id, false));
        reload.callTool(id, "echo");
        QVERIFY(!again.last()[2].toBool());
        QVERIFY(reload.removeServer(id));
    }

    void stdioFailuresAndRecovery() {
        QTemporaryDir dir;
        McpClient client(dir.path());
        QSignalSpy discovery(&client, &McpClient::discoveryFinished);
        const auto missing = client.addLocalServer("bad", "/missing/no-such-command", {}, {}, true);
        client.discoverTools(missing.value("id").toString());
        QTRY_COMPARE(discovery.size(), 1);
        QVERIFY(!discovery.takeFirst()[1].toBool());
        const QString python = QStandardPaths::findExecutable("python3");
        const QStringList args{"-u", "-c", R"PY(
import sys,json,time,pathlib
p = pathlib.Path(sys.argv[1])
n = int(p.read_text()) if p.exists() else 0
p.write_text(str(n+1))
if n == 0: sys.exit(1)
if n == 1: print('x'*300000, file=sys.stderr)
if n == 2: print('x'*300000)
if n == 3: time.sleep(30)
for line in sys.stdin:
    r = json.loads(line)
    if 'id' in r: print(json.dumps(dict(jsonrpc='2.0',id=r['id'],result={'tools':[]})))
)PY", dir.filePath("attempt")};
        auto id = client.addLocalServer("retry", python, args, {}, true).value("id").toString();
        for (int i = 0; i < 5; ++i) {
            client.discoverTools(id);
            QTRY_COMPARE_WITH_TIMEOUT(discovery.size(), 1, 20000);
            const auto response = discovery.takeFirst();
            QCOMPARE(response[1].toBool(), i == 4);
            if (i == 3)
                QVERIFY(response[2].toString().contains("timed out"));
            QVERIFY(!client.busy());
        }
    }

    void mcpEndpointValidationDiscoveryPermissionsToolCallPersistenceAndReset() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // Start a local mock JSON-RPC 2.0 MCP server on loopback.
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QString capturedAuth;
        connect(&server, &QTcpServer::newConnection, &server, [&server, &capturedAuth]() {
            while (auto *sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [sock, &capturedAuth]() {
                    const QByteArray raw = sock->peek(16384);
                    const qsizetype hdrEnd = raw.indexOf("\r\n\r\n");
                    if (hdrEnd < 0)
                        return;
                    const QByteArray headerBlock = raw.left(hdrEnd);
                    qsizetype contentLen = 0;
                    for (const QByteArray &line : headerBlock.split('\n')) {
                        const QByteArray lower = line.trimmed().toLower();
                        if (lower.startsWith("content-length:"))
                            contentLen = lower.mid(15).trimmed().toLongLong();
                        if (lower.startsWith("authorization:"))
                            capturedAuth = QString::fromUtf8(line.trimmed().mid(14).trimmed());
                    }
                    if (raw.size() < hdrEnd + 4 + contentLen)
                        return;
                    const QByteArray full = sock->readAll();
                    const QJsonObject req = QJsonDocument::fromJson(full.mid(hdrEnd + 4, contentLen)).object();
                    const QString method = req.value(QStringLiteral("method")).toString();
                    const QJsonValue id = req.value(QStringLiteral("id"));

                    QJsonObject result;
                    if (method == QStringLiteral("initialize")) {
                        result = QJsonObject{{QStringLiteral("protocolVersion"), QStringLiteral("2024-11-05")}};
                    } else if (method == QStringLiteral("tools/list")) {
                        result = QJsonObject{{QStringLiteral("tools"), QJsonArray{
                            QJsonObject{{QStringLiteral("name"), QStringLiteral("search_docs")},
                                        {QStringLiteral("description"), QStringLiteral("Search course documentation")}}
                        }}};
                    } else if (method == QStringLiteral("tools/call")) {
                        const QString q = req.value(QStringLiteral("params")).toObject()
                            .value(QStringLiteral("arguments")).toObject().value(QStringLiteral("query")).toString();
                        result = QJsonObject{{QStringLiteral("content"), QJsonArray{
                            QJsonObject{{QStringLiteral("type"), QStringLiteral("text")},
                                        {QStringLiteral("text"), QStringLiteral("Found match for: ") + q}}
                        }}};
                    }
                    const QByteArray body = QJsonDocument(QJsonObject{
                        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                        {QStringLiteral("id"), id},
                        {QStringLiteral("result"), result}
                    }).toJson(QJsonDocument::Compact);
                    const QByteArray resp = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                        + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                    sock->write(resp);
                    sock->disconnectFromHost();
                    connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
                });
            }
        });

        McpClient client(dir.path(), false);
        // Reject non-loopback plain HTTP and file URLs.
        QVERIFY(!McpClient::isAllowedEndpoint(QStringLiteral("http://example.com/mcp")));
        QVERIFY(!McpClient::isAllowedEndpoint(QStringLiteral("file:///etc/passwd")));
        QVERIFY(McpClient::isAllowedEndpoint(QStringLiteral("https://mcp.example.com/rpc")));

        const QString localEndpoint = QStringLiteral("http://127.0.0.1:%1/rpc").arg(server.serverPort());
        const QVariantMap added = client.addServer(QStringLiteral("Local Docs"), localEndpoint,
                                                   QStringLiteral("Authorization"), QStringLiteral("secret-key-123"));
        QVERIFY(added.value(QStringLiteral("ok")).toBool());
        const QString serverId = added.value(QStringLiteral("id")).toString();

        // Auth token is never echoed in public server metadata.
        const QVariantMap serverInfo = client.servers().first().toMap();
        QCOMPARE(serverInfo.value(QStringLiteral("hasAuth")).toBool(), true);
        QVERIFY(!serverInfo.contains(QStringLiteral("authToken")));

        // Discover tools over live JSON-RPC 2.0.
        QSignalSpy discSpy(&client, &McpClient::discoveryFinished);
        client.discoverTools(serverId);
        QTRY_COMPARE_WITH_TIMEOUT(discSpy.size(), 1, 5000);
        QCOMPARE(discSpy.first().at(1).toBool(), true);
        QCOMPARE(capturedAuth, QStringLiteral("Bearer secret-key-123"));
        QCOMPARE(client.allTools().size(), 1);
        QCOMPARE(client.toolPermission(serverId, QStringLiteral("search_docs")), QStringLiteral("ask"));

        // Unapproved call under "ask" policy is refused before hitting the server.
        QSignalSpy callSpy(&client, &McpClient::toolCallFinished);
        client.callTool(serverId, QStringLiteral("search_docs"), {{QStringLiteral("query"), QStringLiteral("exam")}}, false);
        QCOMPARE(callSpy.size(), 1);
        QCOMPARE(callSpy.first().at(2).toBool(), false);

        // Approved call succeeds and returns text output.
        callSpy.clear();
        client.callTool(serverId, QStringLiteral("search_docs"), {{QStringLiteral("query"), QStringLiteral("exam")}}, true);
        QTRY_COMPARE_WITH_TIMEOUT(callSpy.size(), 1, 5000);
        QCOMPARE(callSpy.first().at(2).toBool(), true);
        QCOMPARE(callSpy.first().at(3).toString(), QStringLiteral("Found match for: exam"));

        // Block policy hides tool from allTools() and refuses even approved calls.
        QVERIFY(client.setToolPermission(serverId, QStringLiteral("search_docs"), QStringLiteral("block")));
        QCOMPARE(client.allTools().size(), 0);
        callSpy.clear();
        client.callTool(serverId, QStringLiteral("search_docs"), {}, true);
        QCOMPARE(callSpy.size(), 1);
        QCOMPARE(callSpy.first().at(2).toBool(), false);

        // Persistence across reload + reset clears disk and memory.
        McpClient reloaded(dir.path(), false);
        QCOMPARE(reloaded.servers().size(), 1);
        reloaded.reset();
        QCOMPARE(reloaded.servers().size(), 0);
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("mcp.ini"))));

        // Private mode never writes mcp.ini.
        QTemporaryDir privDir;
        QVERIFY(privDir.isValid());
        McpClient privClient(privDir.path(), true);
        QVERIFY(privClient.addServer(QStringLiteral("Priv"), QStringLiteral("https://mcp.example.com/rpc")).value(QStringLiteral("ok")).toBool());
        QVERIFY(!QFileInfo::exists(privDir.filePath(QStringLiteral("mcp.ini"))));
    }

    void libraryProjectsCrudLinksChatsNotesSearchPersistencePrivateAndReset() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        LibraryProjects projects(dir.path(), false);
        const QVariantMap created = projects.createProject(
            QStringLiteral("Lenovo Laptop Hunt"),
            QStringLiteral("32GB RAM under 1500 EUR"),
            QStringLiteral("#0EA5E9"));
        QVERIFY(created.value(QStringLiteral("ok")).toBool());
        const QString pid = created.value(QStringLiteral("id")).toString();
        QCOMPARE(projects.selectedProjectId(), pid);

        QVERIFY(projects.addLink(pid, QStringLiteral("Lenovo Edu Store"), QStringLiteral("https://lenovo.example/edu")).value(QStringLiteral("ok")).toBool());
        // Unsafe link rejected cleanly.
        QVERIFY(!projects.addLink(pid, QStringLiteral("Bad"), QStringLiteral("javascript:alert(1)")).value(QStringLiteral("ok")).toBool());
        // Duplicate URL updates title without duplicating.
        QCOMPARE(projects.addLink(pid, QStringLiteral("Lenovo Education"), QStringLiteral("https://lenovo.example/edu")).value(QStringLiteral("updated")).toBool(), true);
        QVERIFY(projects.attachChat(pid, QStringLiteral("chat-1"), QStringLiteral("ThinkPad Comparison")));
        QVERIFY(projects.addNote(pid, QStringLiteral("Must have matte OLED or IPS screen")));

        QCOMPARE(projects.projects().size(), 1);
        const QVariantMap proj = projects.projects().first().toMap();
        QCOMPARE(proj.value(QStringLiteral("itemCount")).toInt(), 3);
        QCOMPARE(projects.searchProjects(QStringLiteral("matte")).size(), 1);
        QCOMPARE(projects.searchProjects(QStringLiteral("nonexistent")).size(), 0);

        // Persistence across reload and reset.
        LibraryProjects reloaded(dir.path(), false);
        QCOMPARE(reloaded.projects().size(), 1);
        QVERIFY(reloaded.removeLink(pid, QStringLiteral("https://lenovo.example/edu")));
        QVERIFY(reloaded.detachChat(pid, QStringLiteral("chat-1")));
        QVERIFY(reloaded.removeNote(pid, 0));
        QCOMPARE(reloaded.projects().first().toMap().value(QStringLiteral("itemCount")).toInt(), 0);

        reloaded.reset();
        QCOMPARE(reloaded.projects().size(), 0);
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("projects.ini"))));

        // Private mode keeps projects in memory only.
        QTemporaryDir privDir;
        QVERIFY(privDir.isValid());
        LibraryProjects privProjects(privDir.path(), true);
        QVERIFY(privProjects.createProject(QStringLiteral("Temp Project")).value(QStringLiteral("ok")).toBool());
        QVERIFY(!QFileInfo::exists(privDir.filePath(QStringLiteral("projects.ini"))));
    }

    void libraryProjectsRejectsAdditionsAtLimitsWithoutEvictingOldest() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        LibraryProjects projects(dir.path(), false);
        const QString pid = projects.createProject(QStringLiteral("Capacity Test")).value(QStringLiteral("id")).toString();
        QVERIFY(!pid.isEmpty());

        // Fill links to the 60-item limit.
        for (int i = 0; i < 60; ++i) {
            const QVariantMap res = projects.addLink(
                pid,
                QStringLiteral("Link %1").arg(i),
                QStringLiteral("https://example.com/item/%1").arg(i));
            QVERIFY(res.value(QStringLiteral("ok")).toBool());
        }
        // 61st distinct link must be rejected with an explicit error and preserve Link 0.
        const QVariantMap overflowLink = projects.addLink(
            pid, QStringLiteral("Overflow Link"), QStringLiteral("https://example.com/item/overflow"));
        QCOMPARE(overflowLink.value(QStringLiteral("ok")).toBool(), false);
        QVERIFY(!overflowLink.value(QStringLiteral("error")).toString().isEmpty());
        const QVariantList linksAfter = projects.projects().first().toMap().value(QStringLiteral("links")).toList();
        QCOMPARE(linksAfter.size(), 60);
        QCOMPARE(linksAfter.last().toMap().value(QStringLiteral("url")).toString(),
                 QStringLiteral("https://example.com/item/0"));

        // Updating an existing link URL while at capacity still succeeds without exceeding limit.
        const QVariantMap updateExisting = projects.addLink(
            pid, QStringLiteral("Updated Link 0"), QStringLiteral("https://example.com/item/0"));
        QVERIFY(updateExisting.value(QStringLiteral("ok")).toBool());
        QCOMPARE(updateExisting.value(QStringLiteral("updated")).toBool(), true);

        // Fill notes to the 40-item limit.
        for (int i = 0; i < 40; ++i)
            QVERIFY(projects.addNote(pid, QStringLiteral("Note %1").arg(i)));
        // 41st note must be rejected with an explicit error and preserve Note 0.
        QCOMPARE(projects.addNote(pid, QStringLiteral("Overflow Note")), false);
        QVERIFY(!projects.lastError().isEmpty());
        const QStringList notesAfter = projects.projects().first().toMap().value(QStringLiteral("notes")).toStringList();
        QCOMPARE(notesAfter.size(), 40);
        QCOMPARE(notesAfter.last(), QStringLiteral("Note 0"));
    }

    void mcpRejectsNon2xxMismatchedIdAndMalformedJsonRpcResult() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        QTcpServer badServer;
        QVERIFY(badServer.listen(QHostAddress::LocalHost, 0));
        QString mode = QStringLiteral("http500");
        connect(&badServer, &QTcpServer::newConnection, &badServer, [&badServer, &mode]() {
            while (auto *sock = badServer.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [sock, &mode]() {
                    const QByteArray raw = sock->peek(16384);
                    const qsizetype hdrEnd = raw.indexOf("\r\n\r\n");
                    if (hdrEnd < 0)
                        return;
                    qsizetype contentLen = 0;
                    for (const QByteArray &line : raw.left(hdrEnd).split('\n')) {
                        const QByteArray lower = line.trimmed().toLower();
                        if (lower.startsWith("content-length:"))
                            contentLen = lower.mid(15).trimmed().toLongLong();
                    }
                    if (raw.size() < hdrEnd + 4 + contentLen)
                        return;
                    const QByteArray full = sock->readAll();
                    const QByteArray reqBody = full.mid(hdrEnd + 4, contentLen);
                    const QJsonObject req = QJsonDocument::fromJson(reqBody).object();
                    const int reqId = req.value(QStringLiteral("id")).toInt();

                    QByteArray resp;
                    if (mode == QStringLiteral("http500")) {
                        const QByteArray body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}";
                        resp = "HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\nContent-Length: "
                            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                    } else if (mode == QStringLiteral("bad_id")) {
                        const QByteArray body = QJsonDocument(QJsonObject{
                            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                            {QStringLiteral("id"), reqId + 999},
                            {QStringLiteral("result"), QJsonObject{}}
                        }).toJson(QJsonDocument::Compact);
                        resp = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                    } else {
                        const QByteArray body = QJsonDocument(QJsonObject{
                            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                            {QStringLiteral("id"), reqId}
                        }).toJson(QJsonDocument::Compact);
                        resp = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
                    }
                    sock->write(resp);
                    sock->disconnectFromHost();
                    connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
                });
            }
        });

        McpClient client(dir.path(), false);
        const QString endpoint = QStringLiteral("http://127.0.0.1:%1/rpc").arg(badServer.serverPort());
        const QString serverId = client.addServer(QStringLiteral("Bad MCP"), endpoint).value(QStringLiteral("id")).toString();
        QVERIFY(!serverId.isEmpty());

        QSignalSpy discSpy(&client, &McpClient::discoveryFinished);

        // 1. Non-2xx HTTP 500 must fail.
        mode = QStringLiteral("http500");
        client.discoverTools(serverId);
        QTRY_COMPARE_WITH_TIMEOUT(discSpy.size(), 1, 5000);
        QCOMPARE(discSpy.last().at(1).toBool(), false);
        QVERIFY(discSpy.last().at(2).toString().contains(QStringLiteral("500")));

        // 2. Mismatched JSON-RPC id must fail.
        discSpy.clear();
        mode = QStringLiteral("bad_id");
        client.discoverTools(serverId);
        QTRY_COMPARE_WITH_TIMEOUT(discSpy.size(), 1, 5000);
        QCOMPARE(discSpy.last().at(1).toBool(), false);
        QVERIFY(discSpy.last().at(2).toString().contains(QStringLiteral("id"), Qt::CaseInsensitive));

        // 3. 200 OK JSON-RPC response missing result and error must fail.
        discSpy.clear();
        mode = QStringLiteral("missing_result");
        client.discoverTools(serverId);
        QTRY_COMPARE_WITH_TIMEOUT(discSpy.size(), 1, 5000);
        QCOMPARE(discSpy.last().at(1).toBool(), false);
        QVERIFY(discSpy.last().at(2).toString().contains(QStringLiteral("result"), Qt::CaseInsensitive));
    }
};

QTEST_GUILESS_MAIN(McpProjectsTests)
#include "mcp_projects_tests.moc"
