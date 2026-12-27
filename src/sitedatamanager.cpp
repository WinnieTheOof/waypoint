#include "sitedatamanager.h"
#include "workspacecontext.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QMetaObject>
#include <QMetaType>
#include <QQuickWebEngineProfile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>
#include <QSysInfo>
#include <QUrl>
#include <QVariantList>
#include <QWebEngineCookieStore>
#include <QWebEngineProfile>
#include <algorithm>
#include <utility>

namespace {

struct ScopeAllowlist {
    QStringList files;
    QStringList directories;
};

const QHash<QString, ScopeAllowlist> &resetAllowlist() {
    static const QHash<QString, ScopeAllowlist> kMap{
        {QStringLiteral("chats"), {{QStringLiteral("chats.ini"), QStringLiteral("scratchpad.ini")}, {}}},
        {QStringLiteral("meetings"), {{QStringLiteral("waypoint-context.md")}, {QStringLiteral("meetings")}}},
        {QStringLiteral("reports"), {{QStringLiteral("reports.ini")}, {QStringLiteral("reports")}}},
        {QStringLiteral("settings"), {{QStringLiteral("settings.ini"), QStringLiteral("mcp.ini"), QStringLiteral("extensions.ini")}, {}}},
        {QStringLiteral("privacy"), {{QStringLiteral("privacy.ini")}, {}}},
        {QStringLiteral("models"), {{QStringLiteral("models.ini"), QStringLiteral("providers.ini")}, {}}},
        {QStringLiteral("companions"), {{QStringLiteral("companions.ini")}, {}}},
        {QStringLiteral("workspace"), {{QStringLiteral("workspace.ini"), QStringLiteral("routines.ini"), QStringLiteral("projects.ini"), QStringLiteral("waypoint-context.md")}, {}}},
        {QStringLiteral("siteStorage"),
         {{}, {QStringLiteral("Local Storage"), QStringLiteral("IndexedDB"),
               QStringLiteral("Service Worker"), QStringLiteral("Session Storage")}}},
        {QStringLiteral("cache"),
         {{},
          {QStringLiteral("cache"), QStringLiteral("Cache"), QStringLiteral("GPUCache"),
           QStringLiteral("Code Cache")}}},
    };
    return kMap;
}

int countFilesInDirectory(const QString &dirPath) {
    int count = 0;
    QDirIterator it(dirPath, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (!it.fileInfo().isSymLink())
            ++count;
    }
    return count;
}

QString sanitizeUrlString(const QString &raw) {
    // Strip trailing punctuation that often follows URLs in prose.
    QString urlText = raw;
    QString suffix;
    while (!urlText.isEmpty() && QStringLiteral(".,;)]>\"'").contains(urlText.back())) {
        suffix.prepend(urlText.back());
        urlText.chop(1);
    }

    QUrl url(urlText);
    if (url.isValid() && !url.scheme().isEmpty()
        && (!url.host().isEmpty() || url.scheme().compare(QStringLiteral("file"), Qt::CaseInsensitive) == 0)) {
        url.setUserInfo(QString());
        url.setQuery(QString());
        url.setFragment(QString());
        return url.toString(QUrl::FullyEncoded) + suffix;
    }

    // Fallback regex sanitization for partially malformed URLs.
    QString cleaned = urlText;
    static const QRegularExpression kUserInfoRe(QStringLiteral("^([a-zA-Z][a-zA-Z0-9+.-]*://)[^/@\\s]+@"));
    cleaned.replace(kUserInfoRe, QStringLiteral("\\1"));
    const qsizetype qIdx = cleaned.indexOf(QLatin1Char('?'));
    if (qIdx >= 0)
        cleaned.truncate(qIdx);
    const qsizetype fIdx = cleaned.indexOf(QLatin1Char('#'));
    if (fIdx >= 0)
        cleaned.truncate(fIdx);
    return cleaned + suffix;
}

QStringList collectHomePaths() {
    QStringList paths;
    const QString qtHome = QDir::homePath();
    if (!qtHome.isEmpty() && qtHome != QStringLiteral("/"))
        paths.append(qtHome);
    const QString envHome = qEnvironmentVariable("HOME");
    if (!envHome.isEmpty() && envHome != QStringLiteral("/") && !paths.contains(envHome))
        paths.append(envHome);
    for (QString &p : paths) {
        while (p.size() > 1 && p.endsWith(QLatin1Char('/')))
            p.chop(1);
    }
    std::sort(paths.begin(), paths.end(), [](const QString &a, const QString &b) {
        return a.size() > b.size();
    });
    return paths;
}

} // namespace

SiteDataManager::SiteDataManager(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent),
      m_profileDirectory(profileDirectory),
      m_privateMode(privateMode) {}

void SiteDataManager::registerResetHandler(const QString &scope, std::function<void()> handler) {
    if (scope.isEmpty() || !handler)
        return;
    m_resetHandlers[scope].append(std::move(handler));
}

QString SiteDataManager::formatBytes(qint64 bytes) {
    if (bytes < 0)
        bytes = 0;
    if (bytes < 1024)
        return QString::number(bytes) + QStringLiteral(" B");
    if (bytes < 1024LL * 1024)
        return QString::number(static_cast<double>(bytes) / 1024.0, 'f', 1) + QStringLiteral(" KB");
    if (bytes < 1024LL * 1024 * 1024)
        return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0), 'f', 1) + QStringLiteral(" MB");
    return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 'f', 2) + QStringLiteral(" GB");
}

QString SiteDataManager::sanitizeString(const QString &input) {
    if (input.isEmpty())
        return input;

    QString out = input;

    // 1. Strip userinfo, query strings, and fragments from all URLs.
    static const QRegularExpression kUrlRe(
        QStringLiteral("(?i)\\b(?:https?|wss?|ftp|file)://[^\\s<>\"']+"));
    QRegularExpressionMatchIterator it = kUrlRe.globalMatch(out);
    QList<QRegularExpressionMatch> matches;
    while (it.hasNext())
        matches.append(it.next());
    for (qsizetype i = matches.size() - 1; i >= 0; --i) {
        const QRegularExpressionMatch &m = matches.at(i);
        out.replace(m.capturedStart(), m.capturedLength(), sanitizeUrlString(m.captured()));
    }

    // 2. Redact $HOME directory paths to ~.
    const QStringList homePaths = collectHomePaths();
    for (const QString &home : homePaths) {
        if (!home.isEmpty())
            out.replace(home, QStringLiteral("~"));
    }

    // 3. Redact auth headers, cookie headers, inline key=value secrets, and common token prefixes.
    static const QRegularExpression kCookieHeaderRe(
        QStringLiteral("(?i)\\b(set-cookie|cookie)\\s*:\\s*[^\\r\\n]+"));
    out.replace(kCookieHeaderRe, QStringLiteral("\\1: [REDACTED]"));

    static const QRegularExpression kBearerRe(
        QStringLiteral("(?i)\\b(Bearer|Basic)\\s+[A-Za-z0-9._~+/=-]+"));
    out.replace(kBearerRe, QStringLiteral("\\1 [REDACTED]"));

    static const QRegularExpression kKvSecretRe(
        QStringLiteral("(?i)\\b(token|password|passwd|secret|api[_-]?key|authorization|cookie|session[_-]?id)\\s*([:=])\\s*[^\\s,;\"']+"));
    out.replace(kKvSecretRe, QStringLiteral("\\1\\2[REDACTED]"));

    static const QRegularExpression kKnownTokenRe(
        QStringLiteral("\\b(?:sk-[A-Za-z0-9_-]{8,}|gh[pousr]_[A-Za-z0-9]{8,}|AIza[A-Za-z0-9_-]{10,}|xox[baprs]-[A-Za-z0-9-]{8,})\\b"));
    out.replace(kKnownTokenRe, QStringLiteral("[REDACTED]"));

    return out;
}

void SiteDataManager::accumulatePath(const QString &path, CategoryStats *stats) {
    if (!stats)
        return;
    const QFileInfo info(path);
    if (!info.exists() || info.isSymLink())
        return;

    if (info.isFile()) {
        stats->bytes += info.size();
        stats->files += 1;
        return;
    }

    if (info.isDir()) {
        QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo child = it.fileInfo();
            if (!child.isSymLink() && child.isFile()) {
                stats->bytes += child.size();
                stats->files += 1;
            }
        }
    }
}

QVariantMap SiteDataManager::categoryToMap(const CategoryStats &stats) {
    return {
        {QStringLiteral("bytes"), stats.bytes},
        {QStringLiteral("files"), stats.files},
        {QStringLiteral("formatted"), formatBytes(stats.bytes)},
    };
}

void SiteDataManager::attachProfile(QObject *profile) {
    auto *quick = qobject_cast<QQuickWebEngineProfile *>(profile);
    if (!m_privateMode && quick && !quick->isOffTheRecord()) {
        m_storagePath = quick->persistentStoragePath();
        emit dataChanged();
    }
}

QString SiteDataManager::storageRoot(const QString &target) const {
    if (m_privateMode || target.isEmpty())
        return {};
    if (!m_storagePath.isEmpty() && QFileInfo(target) == QFileInfo(m_profileDirectory))
        return m_storagePath;
    const QString nested = QDir(target).filePath(QStringLiteral("webengine"));
    return QFileInfo(nested).isDir() ? nested : target;
}

QVariantMap SiteDataManager::storageSummary(const QString &profileDir) const {
    const QString targetDir = profileDir.isEmpty() ? m_profileDirectory : profileDir;

    CategoryStats chats;
    CategoryStats meetings;
    CategoryStats workspace;
    CategoryStats settings;
    CategoryStats webData;

    const QFileInfo dirInfo(targetDir);
    const bool exists = !targetDir.isEmpty() && dirInfo.exists() && dirInfo.isDir();

    if (exists) {
        const QDir dir(targetDir);
        const QFileInfoList entries = dir.entryInfoList(
            QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const QFileInfo &entry : entries) {
            if (entry.isSymLink())
                continue;
            const QString name = entry.fileName();
            if (name == QStringLiteral("waypoint.lock"))
                continue;

            if (name == QStringLiteral("chats.ini") || name == QStringLiteral("scratchpad.ini")) {
                accumulatePath(entry.filePath(), &chats);
            } else if (name == QStringLiteral("meetings")) {
                accumulatePath(entry.filePath(), &meetings);
            } else if (name == QStringLiteral("workspace.ini")
                       || name == QStringLiteral("waypoint-context.md")
                       || name == QStringLiteral("routines.ini")
                       || name == QStringLiteral("reports")
                       || name == QStringLiteral("reports.ini")) {
                accumulatePath(entry.filePath(), &workspace);
            } else if (name == QStringLiteral("settings.ini")
                       || name == QStringLiteral("privacy.ini")
                       || name == QStringLiteral("models.ini")
                       || name == QStringLiteral("providers.ini")
                       || name == QStringLiteral("companions.ini")) {
                accumulatePath(entry.filePath(), &settings);
            } else {
                accumulatePath(entry.filePath(), &webData);
            }
        }
    }

    CategoryStats siteStorage;
    const QFileInfo root(storageRoot(targetDir));
    if (root.isDir() && !root.isSymLink()) {
        const auto directories = resetAllowlist().value("siteStorage").directories;
        for (const QString &name : directories) {
            const QString path = QDir(root.filePath()).filePath(name);
            if (QFileInfo(path).isDir())
                accumulatePath(path, &siteStorage);
        }
        // The general profile walk already counted nested WebEngine data.
        const QString relative = QDir(targetDir).relativeFilePath(root.absoluteFilePath());
        if (exists && relative != ".." && !relative.startsWith("../")) {
            webData.bytes -= siteStorage.bytes;
            webData.files -= siteStorage.files;
        }
    }

    CategoryStats total;
    total.bytes = chats.bytes + meetings.bytes + workspace.bytes + settings.bytes + webData.bytes + siteStorage.bytes;
    total.files = chats.files + meetings.files + workspace.files + settings.files + webData.files + siteStorage.files;

    return {
        {QStringLiteral("profileExists"), exists},
        {QStringLiteral("chats"), categoryToMap(chats)},
        {QStringLiteral("meetings"), categoryToMap(meetings)},
        {QStringLiteral("workspace"), categoryToMap(workspace)},
        {QStringLiteral("settings"), categoryToMap(settings)},
        {QStringLiteral("siteStorage"), categoryToMap(siteStorage)},
        {QStringLiteral("webData"), categoryToMap(webData)},
        {QStringLiteral("total"), categoryToMap(total)},
        {QStringLiteral("totalBytes"), total.bytes},
        {QStringLiteral("totalFiles"), total.files},
        {QStringLiteral("totalFormatted"), formatBytes(total.bytes)},
    };
}

bool SiteDataManager::clearWebEngineData(QObject *profileObj, bool httpCache, bool cookies, bool visitedLinks) {
    if (!profileObj)
        return false;

    if (auto *quickProfile = qobject_cast<QQuickWebEngineProfile *>(profileObj)) {
        if (httpCache)
            quickProfile->clearHttpCache();
        if (cookies) {
            if (auto *store = quickProfile->cookieStore())
                store->deleteAllCookies();
        }
        if (visitedLinks) {
            if (quickProfile->metaObject()->indexOfMethod("clearAllVisitedLinks()") >= 0)
                QMetaObject::invokeMethod(quickProfile, "clearAllVisitedLinks");
        }
        emit dataChanged();
        return true;
    }

    if (auto *coreProfile = qobject_cast<QWebEngineProfile *>(profileObj)) {
        if (httpCache)
            coreProfile->clearHttpCache();
        if (cookies) {
            if (auto *store = coreProfile->cookieStore())
                store->deleteAllCookies();
        }
        if (visitedLinks)
            coreProfile->clearAllVisitedLinks();
        emit dataChanged();
        return true;
    }

    return false;
}

QVariantMap SiteDataManager::resetLocalProfileData(const QString &profileDir, const QVariantMap &scopes) {
    if (m_privateMode) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("removedFiles"), 0},
            {QStringLiteral("removedPaths"), QStringList{}},
            {QStringLiteral("resetScopes"), QStringList{}},
            {QStringLiteral("error"), tr("Local reset is disabled in a private session.")},
        };
    }

    const QString targetDir = profileDir.isEmpty() ? m_profileDirectory : profileDir;
    const QFileInfo baseInfo(targetDir);
    if (targetDir.isEmpty() || !baseInfo.exists() || !baseInfo.isDir()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("removedFiles"), 0},
            {QStringLiteral("removedPaths"), QStringList{}},
            {QStringLiteral("resetScopes"), QStringList{}},
            {QStringLiteral("error"), tr("Profile directory does not exist.")},
        };
    }

    const QString baseCanonical = baseInfo.canonicalFilePath();
    if (baseCanonical.isEmpty()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("removedFiles"), 0},
            {QStringLiteral("removedPaths"), QStringList{}},
            {QStringLiteral("resetScopes"), QStringList{}},
            {QStringLiteral("error"), tr("Could not resolve profile directory.")},
        };
    }

    const auto &allowlist = resetAllowlist();
    QStringList selectedScopes;
    QSet<QString> filesToRemove;
    QSet<QString> dirsToRemove;

    for (auto it = scopes.constBegin(); it != scopes.constEnd(); ++it) {
        if (!it.value().toBool())
            continue;
        const auto allowIt = allowlist.constFind(it.key());
        if (allowIt == allowlist.constEnd())
            continue;
        selectedScopes.append(it.key());
        for (const QString &f : allowIt.value().files)
            filesToRemove.insert(f);
        for (const QString &d : allowIt.value().directories)
            dirsToRemove.insert(d);
    }
    selectedScopes.sort();

    int removedFiles = 0;
    QStringList removedPaths;
    QSet<QString> failedPaths;
    const QDir baseDir(baseCanonical);

    for (const QString &relFile : filesToRemove) {
        if (relFile.contains(QLatin1Char('/')) || relFile.contains(QLatin1Char('\\')) || relFile.contains(QStringLiteral("..")))
            continue;
        const QString fullPath = baseDir.filePath(relFile);
        const QFileInfo info(fullPath);
        if (!info.exists() || info.isSymLink() || !info.isFile())
            continue;
        if (info.dir().canonicalPath() != baseCanonical)
            continue;
        if (relFile == QStringLiteral("waypoint-context.md") && !WorkspaceContext::isGeneratedFile(fullPath))
            continue;
        if (QFile::remove(fullPath)) {
            ++removedFiles;
            removedPaths.append(relFile);
        } else {
            failedPaths.insert(relFile);
        }
    }

    for (const QString &relDir : dirsToRemove) {
        if (relDir.contains(QLatin1Char('/')) || relDir.contains(QLatin1Char('\\')) || relDir.contains(QStringLiteral("..")))
            continue;
        const bool site = allowlist.value("siteStorage").directories.contains(relDir);
        const QFileInfo root(site ? storageRoot(targetDir) : baseCanonical);
        if (root.isSymLink()) {
            failedPaths.insert(relDir);
            continue;
        }
        const QString fullPath = QDir(root.filePath()).filePath(relDir);
        const QFileInfo info(fullPath);
        if (!info.exists() || info.isSymLink() || !info.isDir())
            continue;
        if (info.dir().canonicalPath() != root.canonicalFilePath())
            continue;
        const int fileCount = countFilesInDirectory(fullPath);
        QDir subDir(fullPath);
        if (subDir.removeRecursively()) {
            removedFiles += fileCount;
            removedPaths.append(relDir);
        } else {
            failedPaths.insert(relDir);
        }
    }

    const QString ownCanonical = m_profileDirectory.isEmpty()
        ? QString()
        : QFileInfo(m_profileDirectory).canonicalFilePath();
    const bool matchesLiveProfile = m_profileDirectory.isEmpty() || ownCanonical == baseCanonical;

    QStringList resetScopes;
    if (matchesLiveProfile) {
        for (const QString &scope : selectedScopes) {
            const auto allowIt = allowlist.constFind(scope);
            if (allowIt == allowlist.constEnd())
                continue;
            bool scopeFailed = false;
            for (const QString &f : allowIt.value().files) {
                if (failedPaths.contains(f))
                    scopeFailed = true;
            }
            for (const QString &d : allowIt.value().directories) {
                if (failedPaths.contains(d))
                    scopeFailed = true;
            }
            if (scopeFailed)
                continue;
            const auto handlers = m_resetHandlers.value(scope);
            if (!handlers.isEmpty()) {
                for (const auto &handler : handlers)
                    handler();
                resetScopes.append(scope);
            }
        }
    }

    removedPaths.sort();
    resetScopes.sort();
    if (removedFiles > 0 || !removedPaths.isEmpty() || !resetScopes.isEmpty())
        emit dataChanged();

    const bool ok = failedPaths.isEmpty();
    return {
        {QStringLiteral("ok"), ok},
        {QStringLiteral("removedFiles"), removedFiles},
        {QStringLiteral("removedPaths"), removedPaths},
        {QStringLiteral("resetScopes"), resetScopes},
        {QStringLiteral("error"), ok ? QString() : tr("Could not remove all selected files.")},
    };
}

bool SiteDataManager::isSensitiveKey(const QString &key) {
    const QString lowered = key.trimmed().toLower();
    static const QStringList kSensitiveTerms{
        QStringLiteral("token"),
        QStringLiteral("cookie"),
        QStringLiteral("password"),
        QStringLiteral("passwd"),
        QStringLiteral("secret"),
        QStringLiteral("authorization"),
        QStringLiteral("api_key"),
        QStringLiteral("apikey"),
        QStringLiteral("api-key"),
        QStringLiteral("transcript"),
        QStringLiteral("message"),
        QStringLiteral("memory"),
        QStringLiteral("memories"),
        QStringLiteral("bearer"),
        QStringLiteral("credential"),
        QStringLiteral("private_key"),
        QStringLiteral("privatekey"),
        QStringLiteral("access_key"),
        QStringLiteral("accesskey"),
    };
    for (const QString &term : kSensitiveTerms) {
        if (lowered.contains(term))
            return true;
    }
    return false;
}

QVariant SiteDataManager::sanitizeVariant(const QVariant &value) {
    switch (value.metaType().id()) {
    case QMetaType::QVariantMap: {
        const QVariantMap inMap = value.toMap();
        QVariantMap outMap;
        for (auto it = inMap.constBegin(); it != inMap.constEnd(); ++it) {
            if (isSensitiveKey(it.key()))
                outMap.insert(it.key(), QStringLiteral("[REDACTED]"));
            else
                outMap.insert(it.key(), sanitizeVariant(it.value()));
        }
        return outMap;
    }
    case QMetaType::QVariantList: {
        const QVariantList inList = value.toList();
        QVariantList outList;
        outList.reserve(inList.size());
        for (const QVariant &item : inList)
            outList.append(sanitizeVariant(item));
        return outList;
    }
    case QMetaType::QStringList: {
        const QStringList inList = value.toStringList();
        QStringList outList;
        outList.reserve(inList.size());
        for (const QString &item : inList)
            outList.append(sanitizeString(item));
        return outList;
    }
    case QMetaType::QUrl: {
        const QUrl rawUrl = value.toUrl();
        if (rawUrl.isValid() && !rawUrl.scheme().isEmpty()) {
            QUrl cleaned = rawUrl;
            cleaned.setUserInfo(QString());
            cleaned.setQuery(QString());
            cleaned.setFragment(QString());
            return sanitizeString(cleaned.toString(QUrl::FullyEncoded));
        }
        return sanitizeString(rawUrl.toString());
    }
    case QMetaType::QString:
        return sanitizeString(value.toString());
    default:
        return value;
    }
}

void SiteDataManager::writeSanitizedMarkdown(QString *out, const QVariantMap &map, int indent) {
    if (!out)
        return;
    const QString prefix(indent * 2, QLatin1Char(' '));
    QStringList keys = map.keys();
    keys.sort();
    for (const QString &key : keys) {
        const QVariant val = map.value(key);
        const QString safeKey = sanitizeString(key);
        if (val.metaType().id() == QMetaType::QVariantMap) {
            *out += prefix + QStringLiteral("- ") + safeKey + QStringLiteral(":\n");
            writeSanitizedMarkdown(out, val.toMap(), indent + 1);
        } else if (val.metaType().id() == QMetaType::QVariantList) {
            const QVariantList list = val.toList();
            *out += prefix + QStringLiteral("- ") + safeKey + QStringLiteral(":\n");
            for (const QVariant &item : list) {
                if (item.metaType().id() == QMetaType::QVariantMap) {
                    writeSanitizedMarkdown(out, item.toMap(), indent + 1);
                } else {
                    *out += prefix + QStringLiteral("  - ") + sanitizeString(item.toString()) + QLatin1Char('\n');
                }
            }
        } else if (val.metaType().id() == QMetaType::QStringList) {
            const QStringList list = val.toStringList();
            *out += prefix + QStringLiteral("- ") + safeKey + QStringLiteral(": ")
                + (list.isEmpty() ? QStringLiteral("(none)") : list.join(QStringLiteral(", ")))
                + QLatin1Char('\n');
        } else if (val.metaType().id() == QMetaType::Bool) {
            *out += prefix + QStringLiteral("- ") + safeKey + QStringLiteral(": ")
                + (val.toBool() ? QStringLiteral("true") : QStringLiteral("false"))
                + QLatin1Char('\n');
        } else {
            *out += prefix + QStringLiteral("- ") + safeKey + QStringLiteral(": ")
                + sanitizeString(val.toString()) + QLatin1Char('\n');
        }
    }
}

QVariantMap SiteDataManager::exportSupportLog(const QString &destinationPathOrDir,
                                              const QVariantMap &diagnostics) const {
    QString dest = destinationPathOrDir.trimmed();
    if (dest.isEmpty()) {
        dest = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (dest.isEmpty())
            dest = QDir::tempPath();
    }

    QString targetPath;
    const QString lowered = dest.toLower();
    if (lowered.endsWith(QStringLiteral(".md")) || lowered.endsWith(QStringLiteral(".txt"))) {
        targetPath = dest;
        const QFileInfo info(targetPath);
        if (!QDir().mkpath(info.absolutePath())) {
            return {
                {QStringLiteral("ok"), false},
                {QStringLiteral("path"), QString()},
                {QStringLiteral("error"), tr("Could not create the export folder.")},
            };
        }
    } else {
        if (!QDir().mkpath(dest)) {
            return {
                {QStringLiteral("ok"), false},
                {QStringLiteral("path"), QString()},
                {QStringLiteral("error"), tr("Could not create the export folder.")},
            };
        }
        const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        const QDir outDir(dest);
        targetPath = outDir.filePath(QStringLiteral("waypoint-support-log-%1.md").arg(stamp));
        int suffix = 1;
        while (QFileInfo::exists(targetPath)) {
            targetPath = outDir.filePath(QStringLiteral("waypoint-support-log-%1-%2.md").arg(stamp).arg(suffix++));
        }
    }

    const QVariantMap summary = storageSummary();
    const QVariantMap sanitizedDiagnostics = sanitizeVariant(diagnostics).toMap();

    QString md;
    md += QStringLiteral("# Waypoint Support Log\n\n");
    md += QStringLiteral("- Generated: %1\n\n")
              .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    md += QStringLiteral("## Environment\n");
    const QString appName = QCoreApplication::applicationName().isEmpty()
        ? QStringLiteral("waypoint")
        : QCoreApplication::applicationName();
    const QString appVersion = QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral("unknown")
        : QCoreApplication::applicationVersion();
    md += QStringLiteral("- Application: %1 %2\n").arg(appName, appVersion);
    md += QStringLiteral("- Qt version: %1\n").arg(QString::fromLatin1(qVersion()));
    md += QStringLiteral("- OS: %1\n").arg(QSysInfo::prettyProductName());
    md += QStringLiteral("- Kernel: %1 %2\n").arg(QSysInfo::kernelType(), QSysInfo::kernelVersion());
    md += QStringLiteral("- Architecture: %1\n").arg(QSysInfo::currentCpuArchitecture());
    md += QStringLiteral("- Private session: %1\n").arg(m_privateMode ? QStringLiteral("yes") : QStringLiteral("no"));
    md += QStringLiteral("- Profile directory: %1\n\n")
              .arg(m_profileDirectory.isEmpty() ? QStringLiteral("(none)") : sanitizeString(m_profileDirectory));

    md += QStringLiteral("## Storage Summary\n");
    const QStringList categories{
        QStringLiteral("chats"), QStringLiteral("meetings"), QStringLiteral("workspace"),
        QStringLiteral("settings"), QStringLiteral("webData"), QStringLiteral("total"),
    };
    for (const QString &cat : categories) {
        const QVariantMap entry = summary.value(cat).toMap();
        md += QStringLiteral("- %1: %2 (%3 files, %4 bytes)\n")
                  .arg(cat,
                       entry.value(QStringLiteral("formatted")).toString(),
                       QString::number(entry.value(QStringLiteral("files")).toInt()),
                       QString::number(entry.value(QStringLiteral("bytes")).toLongLong()));
    }

    md += QStringLiteral("\n## Diagnostics\n");
    if (sanitizedDiagnostics.isEmpty()) {
        md += QStringLiteral("- (none)\n");
    } else {
        writeSanitizedMarkdown(&md, sanitizedDiagnostics, 0);
    }

    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("path"), QString()},
            {QStringLiteral("error"), tr("Could not write the support log.")},
        };
    }

    const QByteArray bytes = md.toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("path"), QString()},
            {QStringLiteral("error"), tr("Could not write the support log.")},
        };
    }

    return {
        {QStringLiteral("ok"), true},
        {QStringLiteral("path"), targetPath},
        {QStringLiteral("error"), QString()},
    };
}
