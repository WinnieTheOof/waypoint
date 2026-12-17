#include "mcpclient.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <functional>

namespace {
constexpr qint64 kMaxResponseBytes = 262144;
constexpr int kRequestTimeoutMs = 15000;

bool isValidPermission(const QString &decision) {
    return decision == QStringLiteral("ask")
        || decision == QStringLiteral("allow")
        || decision == QStringLiteral("block");
}

QString sanitizeHeaderName(const QString &raw) {
    const QString trimmed = raw.trimmed().left(64);
    if (trimmed.isEmpty())
        return QStringLiteral("Authorization");
    for (const QChar ch : trimmed) {
        if (!ch.isLetterOrNumber() && ch != QLatin1Char('-') && ch != QLatin1Char('_'))
            return QStringLiteral("Authorization");
    }
    return trimmed;
}

QString extractToolOutputText(const QVariantMap &result) {
    const QVariantList content = result.value(QStringLiteral("content")).toList();
    QStringList parts;
    for (const QVariant &entry : content) {
        const QVariantMap obj = entry.toMap();
        const QString text = obj.value(QStringLiteral("text")).toString().trimmed();
        if (!text.isEmpty())
            parts.append(text);
    }
    if (!parts.isEmpty())
        return parts.join(QStringLiteral("\n\n")).left(16000);
    return QString::fromUtf8(QJsonDocument::fromVariant(result).toJson(QJsonDocument::Compact)).left(16000);
}
} // namespace

McpClient::McpClient(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent), m_privateMode(privateMode) {
    if (!profileDirectory.trimmed().isEmpty()) {
        m_settingsPath = QDir(profileDirectory.trimmed()).filePath(QStringLiteral("mcp.ini"));
    } else if (!m_privateMode) {
        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (!appData.isEmpty())
            m_settingsPath = QDir(appData).filePath(QStringLiteral("mcp.ini"));
    }
    loadFromDisk();
}

bool McpClient::isAllowedEndpoint(const QString &rawUrl, QUrl *normalized) {
    const QString trimmed = rawUrl.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 2048)
        return false;
    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty())
        return false;
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("https")) {
        if (normalized)
            *normalized = url;
        return true;
    }
    if (scheme == QStringLiteral("http")) {
        const QString host = url.host().toLower();
        QHostAddress addr;
        const bool loopback = host == QStringLiteral("localhost")
            || (addr.setAddress(host) && addr.isLoopback());
        if (loopback) {
            if (normalized)
                *normalized = url;
            return true;
        }
    }
    return false;
}

void McpClient::loadFromDisk() {
    m_servers.clear();
    if (m_privateMode || m_settingsPath.isEmpty() || !QFileInfo::exists(m_settingsPath))
        return;

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const int count = settings.beginReadArray(QStringLiteral("servers"));
    for (int i = 0; i < count && m_servers.size() < 24; ++i) {
        settings.setArrayIndex(i);
        ServerRecord rec;
        rec.id = settings.value(QStringLiteral("id")).toString().trimmed();
        rec.name = settings.value(QStringLiteral("name")).toString().simplified().left(80);
        QUrl url;
        if (rec.id.isEmpty() || rec.name.isEmpty()
                || !isAllowedEndpoint(settings.value(QStringLiteral("endpoint")).toString(), &url))
            continue;
        rec.endpoint = url.toString(QUrl::FullyEncoded);
        rec.authHeaderName = sanitizeHeaderName(settings.value(QStringLiteral("authHeaderName")).toString());
        rec.authToken = settings.value(QStringLiteral("authToken")).toString().left(512);
        rec.enabled = settings.value(QStringLiteral("enabled"), true).toBool();
        rec.tools = settings.value(QStringLiteral("tools")).toList();
        rec.permissions = settings.value(QStringLiteral("permissions")).toMap();
        m_servers.append(rec);
    }
    settings.endArray();
}

void McpClient::persist() const {
    if (m_privateMode || m_settingsPath.isEmpty())
        return;
    const QFileInfo info(m_settingsPath);
    QDir().mkpath(info.absolutePath());

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    settings.remove(QStringLiteral("servers"));
    settings.beginWriteArray(QStringLiteral("servers"), static_cast<int>(m_servers.size()));
    for (int i = 0; i < m_servers.size(); ++i) {
        settings.setArrayIndex(i);
        const ServerRecord &rec = m_servers.at(i);
        settings.setValue(QStringLiteral("id"), rec.id);
        settings.setValue(QStringLiteral("name"), rec.name);
        settings.setValue(QStringLiteral("endpoint"), rec.endpoint);
        settings.setValue(QStringLiteral("authHeaderName"), rec.authHeaderName);
        settings.setValue(QStringLiteral("authToken"), rec.authToken);
        settings.setValue(QStringLiteral("enabled"), rec.enabled);
        settings.setValue(QStringLiteral("tools"), rec.tools);
        settings.setValue(QStringLiteral("permissions"), rec.permissions);
    }
    settings.endArray();
    settings.sync();
}

int McpClient::findServerIndex(const QString &serverId) const {
    for (int i = 0; i < m_servers.size(); ++i) {
        if (m_servers.at(i).id == serverId)
            return i;
    }
    return -1;
}

QVariantList McpClient::servers() const {
    QVariantList out;
    for (const ServerRecord &rec : m_servers) {
        QVariantList annotatedTools;
        for (const QVariant &entry : rec.tools) {
            QVariantMap tool = entry.toMap();
            const QString toolName = tool.value(QStringLiteral("name")).toString();
            const QString perm = rec.permissions.value(toolName, QStringLiteral("ask")).toString();
            tool.insert(QStringLiteral("permission"), isValidPermission(perm) ? perm : QStringLiteral("ask"));
            annotatedTools.append(tool);
        }
        out.append(QVariantMap{
            {QStringLiteral("id"), rec.id},
            {QStringLiteral("name"), rec.name},
            {QStringLiteral("endpoint"), rec.endpoint},
            {QStringLiteral("authHeaderName"), rec.authHeaderName},
            {QStringLiteral("hasAuth"), !rec.authToken.isEmpty()},
            {QStringLiteral("enabled"), rec.enabled},
            {QStringLiteral("status"), rec.status},
            {QStringLiteral("tools"), annotatedTools},
            {QStringLiteral("toolCount"), annotatedTools.size()}
        });
    }
    return out;
}

QVariantMap McpClient::addServer(const QString &name, const QString &endpointUrl,
                                 const QString &authHeaderName, const QString &authToken) {
    const QString cleanName = name.simplified().left(80);
    if (cleanName.isEmpty()) {
        m_lastError = tr("Enter a server name.");
        emit changed();
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), m_lastError}};
    }
    QUrl parsedUrl;
    if (!isAllowedEndpoint(endpointUrl, &parsedUrl)) {
        m_lastError = tr("MCP endpoints must use https:// (or http://localhost for local servers).");
        emit changed();
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), m_lastError}};
    }
    const QString normalizedUrl = parsedUrl.toString(QUrl::FullyEncoded);
    for (const ServerRecord &existing : m_servers) {
        if (existing.endpoint == normalizedUrl) {
            m_lastError = tr("That MCP server endpoint is already configured.");
            emit changed();
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), m_lastError}};
        }
    }
    ServerRecord rec;
    rec.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    rec.name = cleanName;
    rec.endpoint = normalizedUrl;
    rec.authHeaderName = sanitizeHeaderName(authHeaderName);
    rec.authToken = authToken.trimmed().left(512);
    rec.enabled = true;
    rec.status = tr("Not connected yet");
    m_servers.append(rec);
    m_lastError.clear();
    persist();
    emit changed();
    return {{QStringLiteral("ok"), true}, {QStringLiteral("id"), rec.id}};
}

bool McpClient::removeServer(const QString &serverId) {
    const int idx = findServerIndex(serverId);
    if (idx < 0)
        return false;
    m_servers.removeAt(idx);
    persist();
    emit changed();
    return true;
}

bool McpClient::setServerEnabled(const QString &serverId, bool enabled) {
    const int idx = findServerIndex(serverId);
    if (idx < 0)
        return false;
    if (m_servers[idx].enabled == enabled)
        return true;
    m_servers[idx].enabled = enabled;
    persist();
    emit changed();
    return true;
}

bool McpClient::setToolPermission(const QString &serverId, const QString &toolName, const QString &decision) {
    const int idx = findServerIndex(serverId);
    const QString cleanTool = toolName.trimmed();
    const QString cleanDecision = decision.trimmed().toLower();
    if (idx < 0 || cleanTool.isEmpty() || !isValidPermission(cleanDecision))
        return false;
    m_servers[idx].permissions.insert(cleanTool, cleanDecision);
    persist();
    emit changed();
    return true;
}

QString McpClient::toolPermission(const QString &serverId, const QString &toolName) const {
    const int idx = findServerIndex(serverId);
    if (idx < 0)
        return QStringLiteral("block");
    const QString perm = m_servers.at(idx).permissions.value(toolName.trimmed(), QStringLiteral("ask")).toString();
    return isValidPermission(perm) ? perm : QStringLiteral("ask");
}

void McpClient::postJsonRpc(const ServerRecord &server, const QString &method, const QVariantMap &params,
                            std::function<void(bool, const QVariantMap &, const QString &)> callback) {
    QNetworkRequest req(QUrl(server.endpoint));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("Accept", "application/json");
    if (!server.authToken.isEmpty()) {
        const QByteArray header = server.authHeaderName.toUtf8();
        const QByteArray value = server.authHeaderName.compare(QStringLiteral("Authorization"), Qt::CaseInsensitive) == 0
                && !server.authToken.contains(QLatin1Char(' '))
            ? ("Bearer " + server.authToken).toUtf8()
            : server.authToken.toUtf8();
        req.setRawHeader(header, value);
    }

    const int expectedId = m_nextRpcId++;
    const QJsonObject payload{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
        {QStringLiteral("id"), expectedId},
        {QStringLiteral("method"), method},
        {QStringLiteral("params"), QJsonObject::fromVariantMap(params)}
    };

    ++m_activeRequests;
    emit changed();

    QNetworkReply *reply = m_network.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    auto *timer = new QTimer(reply);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, reply, [reply]() {
        if (reply->isRunning())
            reply->abort();
    });
    timer->start(kRequestTimeoutMs);

    connect(reply, &QNetworkReply::finished, this, [this, reply, timer, expectedId, cb = std::move(callback)]() mutable {
        timer->stop();
        if (m_activeRequests > 0)
            --m_activeRequests;
        const QNetworkReply::NetworkError netErr = reply->error();
        const QString errStr = reply->errorString();
        const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int httpStatus = statusAttr.isValid() ? statusAttr.toInt() : 0;
        const QByteArray body = reply->read(kMaxResponseBytes + 1);
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError) {
            m_lastError = httpStatus >= 400
                ? tr("MCP server returned HTTP %1.").arg(httpStatus)
                : errStr;
            emit changed();
            cb(false, {}, m_lastError);
            return;
        }
        if (httpStatus < 200 || httpStatus >= 300) {
            m_lastError = tr("MCP server returned HTTP %1.").arg(httpStatus);
            emit changed();
            cb(false, {}, m_lastError);
            return;
        }
        if (body.size() > kMaxResponseBytes) {
            m_lastError = tr("MCP response exceeded the 256 KB safety limit.");
            emit changed();
            cb(false, {}, m_lastError);
            return;
        }
        QJsonParseError parseErr;
        const QJsonDocument doc = QJsonDocument::fromJson(body, &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            m_lastError = tr("MCP server returned invalid JSON.");
            emit changed();
            cb(false, {}, m_lastError);
            return;
        }
        const QJsonObject obj = doc.object();
        if (obj.value(QStringLiteral("jsonrpc")).toString() != QStringLiteral("2.0")) {
            m_lastError = tr("MCP server did not return a JSON-RPC 2.0 response.");
            emit changed();
            cb(false, {}, m_lastError);
            return;
        }
        if (!obj.contains(QStringLiteral("id")) || !obj.value(QStringLiteral("id")).isDouble()
                || obj.value(QStringLiteral("id")).toInt(-1) != expectedId) {
            m_lastError = tr("MCP server returned a mismatched JSON-RPC response id.");
            emit changed();
            cb(false, {}, m_lastError);
            return;
        }
        if (obj.contains(QStringLiteral("error"))) {
            const QString msg = obj.value(QStringLiteral("error")).isObject()
                ? obj.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString()
                : QString();
            m_lastError = msg.isEmpty() ? tr("MCP server returned an error.") : msg;
            emit changed();
            cb(false, {}, m_lastError);
            return;
        }
        if (!obj.contains(QStringLiteral("result")) || !obj.value(QStringLiteral("result")).isObject()) {
            m_lastError = tr("MCP server returned a JSON-RPC response without a valid result.");
            emit changed();
            cb(false, {}, m_lastError);
            return;
        }
        m_lastError.clear();
        emit changed();
        cb(true, obj.value(QStringLiteral("result")).toObject().toVariantMap(), {});
    });
}

void McpClient::discoverTools(const QString &serverId) {
    const int idx = findServerIndex(serverId);
    if (idx < 0) {
        emit discoveryFinished(serverId, false, tr("Server not found."));
        return;
    }
    const ServerRecord snapshot = m_servers.at(idx);
    const QVariantMap initParams{
        {QStringLiteral("protocolVersion"), QStringLiteral("2024-11-05")},
        {QStringLiteral("capabilities"), QVariantMap{}},
        {QStringLiteral("clientInfo"), QVariantMap{
            {QStringLiteral("name"), QStringLiteral("Waypoint")},
            {QStringLiteral("version"), QStringLiteral("1.0")}
        }}
    };
    postJsonRpc(snapshot, QStringLiteral("initialize"), initParams,
                [this, serverId](bool initOk, const QVariantMap &, const QString &initErr) {
        const int curIdx = findServerIndex(serverId);
        if (curIdx < 0)
            return;
        if (!initOk) {
            m_servers[curIdx].status = initErr;
            emit changed();
            emit discoveryFinished(serverId, false, initErr);
            return;
        }
        const ServerRecord currentSnap = m_servers.at(curIdx);
        postJsonRpc(currentSnap, QStringLiteral("tools/list"), {},
                    [this, serverId](bool listOk, const QVariantMap &res, const QString &listErr) {
            const int targetIdx = findServerIndex(serverId);
            if (targetIdx < 0)
                return;
            if (!listOk) {
                m_servers[targetIdx].status = listErr;
                emit changed();
                emit discoveryFinished(serverId, false, listErr);
                return;
            }
            QVariantList cleanTools;
            for (const QVariant &entry : res.value(QStringLiteral("tools")).toList()) {
                const QVariantMap raw = entry.toMap();
                const QString name = raw.value(QStringLiteral("name")).toString().trimmed().left(80);
                if (name.isEmpty())
                    continue;
                cleanTools.append(QVariantMap{
                    {QStringLiteral("name"), name},
                    {QStringLiteral("description"), raw.value(QStringLiteral("description")).toString().simplified().left(300)}
                });
                if (cleanTools.size() >= 60)
                    break;
            }
            m_servers[targetIdx].tools = cleanTools;
            m_servers[targetIdx].status = tr("Connected · %1 tools").arg(cleanTools.size());
            persist();
            emit changed();
            emit discoveryFinished(serverId, true, m_servers[targetIdx].status);
        });
    });
}

void McpClient::callTool(const QString &serverId, const QString &toolName,
                         const QVariantMap &arguments, bool approved) {
    const int idx = findServerIndex(serverId);
    if (idx < 0 || !m_servers.at(idx).enabled) {
        const QString msg = tr("MCP server is disabled or unavailable.");
        emit toolCallFinished(serverId, toolName, false, msg);
        return;
    }
    const QString perm = toolPermission(serverId, toolName);
    if (perm == QStringLiteral("block")) {
        const QString msg = tr("Tool “%1” is blocked by MCP permissions.").arg(toolName);
        emit toolCallFinished(serverId, toolName, false, msg);
        return;
    }
    if (perm == QStringLiteral("ask") && !approved) {
        const QString msg = tr("Approval is required before calling “%1”.").arg(toolName);
        emit toolCallFinished(serverId, toolName, false, msg);
        return;
    }
    const ServerRecord snap = m_servers.at(idx);
    const QVariantMap params{
        {QStringLiteral("name"), toolName.trimmed()},
        {QStringLiteral("arguments"), arguments}
    };
    postJsonRpc(snap, QStringLiteral("tools/call"), params,
                [this, serverId, toolName](bool ok, const QVariantMap &res, const QString &err) {
        if (!ok) {
            emit toolCallFinished(serverId, toolName, false, err);
            return;
        }
        if (res.value(QStringLiteral("isError")).toBool()) {
            emit toolCallFinished(serverId, toolName, false, extractToolOutputText(res));
            return;
        }
        emit toolCallFinished(serverId, toolName, true, extractToolOutputText(res));
    });
}

QVariantList McpClient::allTools() const {
    QVariantList result;
    for (const ServerRecord &rec : m_servers) {
        if (!rec.enabled)
            continue;
        for (const QVariant &entry : rec.tools) {
            const QVariantMap tool = entry.toMap();
            const QString toolName = tool.value(QStringLiteral("name")).toString();
            const QString perm = rec.permissions.value(toolName, QStringLiteral("ask")).toString();
            if (perm == QStringLiteral("block"))
                continue;
            result.append(QVariantMap{
                {QStringLiteral("serverId"), rec.id},
                {QStringLiteral("serverName"), rec.name},
                {QStringLiteral("name"), toolName},
                {QStringLiteral("description"), tool.value(QStringLiteral("description")).toString()},
                {QStringLiteral("permission"), isValidPermission(perm) ? perm : QStringLiteral("ask")}
            });
        }
    }
    return result;
}

void McpClient::reset() {
    m_servers.clear();
    m_lastError.clear();
    if (!m_privateMode && !m_settingsPath.isEmpty())
        QFile::remove(m_settingsPath);
    emit changed();
}
