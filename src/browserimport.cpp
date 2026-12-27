#include "browserimport.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QList>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrl>
#include <QUuid>

namespace {
constexpr int kMaxBookmarks = 5000;
constexpr int kMaxHistory = 5000;
constexpr int kMaxImportedTabs = 100;
constexpr qint64 kMaxJsonBytes = 64LL * 1024LL * 1024LL;
constexpr qint64 kMaxHtmlBytes = 32LL * 1024LL * 1024LL;
constexpr qint64 kChromeEpochOffsetMicros = 11644473600000000LL;
constexpr int kMaxFolderDepth = 32;

struct ChromiumFamily {
    const char *relativeConfigPath;
    const char *idPrefix;
    const char *displayName;
};

constexpr ChromiumFamily kChromiumFamilies[] = {
    {"google-chrome", "chrome", "Google Chrome"},
    {"chromium", "chromium", "Chromium"},
    {"BraveSoftware/Brave-Browser", "brave", "Brave"},
    {"vivaldi", "vivaldi", "Vivaldi"},
    {"microsoft-edge", "edge", "Microsoft Edge"},
};

constexpr ChromiumFamily kMacChromiumFamilies[] = {
    {"Google/Chrome", "chrome", "Google Chrome"},
    {"Chromium", "chromium", "Chromium"},
    {"BraveSoftware/Brave-Browser", "brave", "Brave"},
    {"Vivaldi", "vivaldi", "Vivaldi"},
    {"Microsoft Edge", "edge", "Microsoft Edge"},
};

QString resolveLocalPath(const QString &input) {
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty())
        return {};
    if (trimmed.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) {
        const QUrl url(trimmed);
        if (url.isLocalFile() && url.host().isEmpty())
            return QDir::cleanPath(url.toLocalFile());
        return {};
    }
    return QDir::cleanPath(trimmed);
}

QUrl sanitizeWebUrl(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 4096)
        return {};
    for (const QChar ch : trimmed) {
        if (ch.category() == QChar::Other_Control)
            return {};
    }
    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty())
        return {};
    const QString scheme = url.scheme();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
        return {};
    return url;
}

QString formatIsoFromEpochMs(qint64 msecs) {
    if (msecs <= 0)
        return {};
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(msecs, QTimeZone::utc()).toUTC();
    return dt.isValid() ? dt.toString(Qt::ISODate) : QString();
}

QString formatChromeTimestamp(qint64 value) {
    if (value <= 0)
        return {};
    if (value > kChromeEpochOffsetMicros)
        return formatIsoFromEpochMs((value - kChromeEpochOffsetMicros) / 1000LL);
    if (value > 100000000000000LL)
        return formatIsoFromEpochMs(value / 1000LL);
    if (value > 100000000000LL)
        return formatIsoFromEpochMs(value);
    return formatIsoFromEpochMs(value * 1000LL);
}

QString formatFirefoxTimestamp(qint64 value) {
    if (value <= 0)
        return {};
    if (value > 100000000000000LL)
        return formatIsoFromEpochMs(value / 1000LL);
    if (value > 100000000000LL)
        return formatIsoFromEpochMs(value);
    return formatIsoFromEpochMs(value * 1000LL);
}

QString formatJsonTimestamp(const QJsonValue &value) {
    if (value.isString()) {
        const QString text = value.toString().trimmed();
        if (text.isEmpty())
            return {};
        const QDateTime parsed = QDateTime::fromString(text, Qt::ISODateWithMs);
        if (parsed.isValid())
            return parsed.toUTC().toString(Qt::ISODate);
        const QDateTime parsedBasic = QDateTime::fromString(text, Qt::ISODate);
        if (parsedBasic.isValid())
            return parsedBasic.toUTC().toString(Qt::ISODate);
        bool numeric = false;
        const qint64 num = text.toLongLong(&numeric);
        if (numeric && num > 0)
            return formatFirefoxTimestamp(num);
        return text.left(64);
    }
    if (value.isDouble()) {
        const qint64 num = static_cast<qint64>(value.toDouble());
        if (num <= 0)
            return {};
        if (num > kChromeEpochOffsetMicros)
            return formatChromeTimestamp(num);
        return formatFirefoxTimestamp(num);
    }
    return {};
}

QString decodeHtmlEntities(QString text) {
    static const QRegularExpression numericHex(QStringLiteral("&#[xX]([0-9A-Fa-f]{1,6});"));
    static const QRegularExpression numericDec(QStringLiteral("&#([0-9]{1,7});"));

    auto replaceNumeric = [](QString &input, const QRegularExpression &rx, int base) {
        qsizetype offset = 0;
        while (true) {
            const QRegularExpressionMatch match = rx.match(input, offset);
            if (!match.hasMatch())
                break;
            bool ok = false;
            const uint codePoint = match.captured(1).toUInt(&ok, base);
            QString replacement;
            if (ok && codePoint > 0 && codePoint <= 0x10FFFFU) {
                const char32_t cp = static_cast<char32_t>(codePoint);
                replacement = QString::fromUcs4(&cp, 1);
            }
            input.replace(match.capturedStart(), match.capturedLength(), replacement);
            offset = match.capturedStart() + replacement.size();
        }
    };

    replaceNumeric(text, numericHex, 16);
    replaceNumeric(text, numericDec, 10);
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return text;
}

QString stripHtmlTags(QString text) {
    static const QRegularExpression tagRx(QStringLiteral("<[^>]*>"));
    text.remove(tagRx);
    return decodeHtmlEntities(text).simplified();
}

struct ImportAccumulator {
    QVariantList bookmarks;
    QVariantList history;
    QSet<QString> seenBookmarks;
    QSet<QString> seenHistory;
    QStringList warnings;
    int skippedUnsafe = 0;
    bool bookmarksCapped = false;
    bool historyCapped = false;

    void addBookmark(const QString &rawUrl, const QString &title, const QString &folder) {
        const QUrl url = sanitizeWebUrl(rawUrl);
        if (!url.isValid()) {
            if (!rawUrl.trimmed().isEmpty())
                ++skippedUnsafe;
            return;
        }
        const QString canonical = url.toString();
        if (seenBookmarks.contains(canonical))
            return;
        if (bookmarks.size() >= kMaxBookmarks) {
            bookmarksCapped = true;
            return;
        }
        seenBookmarks.insert(canonical);
        QString cleanTitle = title.simplified().left(200);
        if (cleanTitle.isEmpty())
            cleanTitle = url.host();
        bookmarks.append(QVariantMap{
            {QStringLiteral("url"), canonical},
            {QStringLiteral("title"), cleanTitle},
            {QStringLiteral("folder"), folder.simplified().left(160)},
        });
    }

    void addHistory(const QString &rawUrl, const QString &title, const QString &visitedAt) {
        const QUrl url = sanitizeWebUrl(rawUrl);
        if (!url.isValid()) {
            if (!rawUrl.trimmed().isEmpty())
                ++skippedUnsafe;
            return;
        }
        const QString canonical = url.toString();
        if (seenHistory.contains(canonical))
            return;
        if (history.size() >= kMaxHistory) {
            historyCapped = true;
            return;
        }
        seenHistory.insert(canonical);
        QString cleanTitle = title.simplified().left(200);
        if (cleanTitle.isEmpty())
            cleanTitle = url.host();
        history.append(QVariantMap{
            {QStringLiteral("url"), canonical},
            {QStringLiteral("title"), cleanTitle},
            {QStringLiteral("visitedAt"), visitedAt.trimmed().left(64)},
        });
    }

    void finalizeWarnings() {
        if (skippedUnsafe > 0)
            warnings.append(BrowserImport::tr("Skipped %1 unsupported or invalid URLs.").arg(skippedUnsafe));
        if (bookmarksCapped)
            warnings.append(BrowserImport::tr("Bookmark import was capped at %1 entries.").arg(kMaxBookmarks));
        if (historyCapped)
            warnings.append(BrowserImport::tr("History import was capped at %1 entries.").arg(kMaxHistory));
    }
};

void walkChromiumBookmarkNode(const QJsonObject &node, const QString &parentFolder, ImportAccumulator &acc, int depth) {
    if (depth > kMaxFolderDepth)
        return;
    const QString type = node.value(QStringLiteral("type")).toString();
    const QString name = node.value(QStringLiteral("name")).toString().simplified();
    if (type == QStringLiteral("url")) {
        acc.addBookmark(node.value(QStringLiteral("url")).toString(), name, parentFolder);
        return;
    }
    if (type == QStringLiteral("folder") || node.value(QStringLiteral("children")).isArray()) {
        QString nextFolder = parentFolder;
        if (!name.isEmpty())
            nextFolder = nextFolder.isEmpty() ? name : (nextFolder + QStringLiteral(" / ") + name);
        const QJsonArray children = node.value(QStringLiteral("children")).toArray();
        for (const QJsonValue &child : children) {
            if (child.isObject())
                walkChromiumBookmarkNode(child.toObject(), nextFolder, acc, depth + 1);
        }
    }
}

void parseChromiumBookmarksObject(const QJsonObject &root, ImportAccumulator &acc) {
    const QJsonObject roots = root.value(QStringLiteral("roots")).toObject();
    QStringList keys = roots.keys();
    keys.sort();
    for (const QString &key : keys) {
        const QJsonValue section = roots.value(key);
        if (section.isObject())
            walkChromiumBookmarkNode(section.toObject(), QString(), acc, 0);
    }
}

void walkFirefoxBookmarkNode(const QJsonObject &node, const QString &parentFolder, ImportAccumulator &acc, int depth) {
    if (depth > kMaxFolderDepth)
        return;
    const int typeCode = node.value(QStringLiteral("typeCode")).toInt(0);
    const QString type = node.value(QStringLiteral("type")).toString();
    const QString title = node.value(QStringLiteral("title")).toString().simplified();
    const QString uri = node.value(QStringLiteral("uri")).toString(node.value(QStringLiteral("url")).toString());
    const bool isFolder = (typeCode == 2)
        || (type == QStringLiteral("text/x-moz-place-container"))
        || node.value(QStringLiteral("children")).isArray();

    if (!isFolder && (typeCode == 1 || type == QStringLiteral("text/x-moz-place") || !uri.isEmpty())) {
        acc.addBookmark(uri, title, parentFolder);
        return;
    }

    if (isFolder) {
        QString nextFolder = parentFolder;
        const bool isRootContainer = (depth == 0)
            && (title.isEmpty() || title.compare(QStringLiteral("root"), Qt::CaseInsensitive) == 0
                || node.value(QStringLiteral("root")).toString() == QStringLiteral("placesRoot"));
        if (!isRootContainer && !title.isEmpty())
            nextFolder = nextFolder.isEmpty() ? title : (nextFolder + QStringLiteral(" / ") + title);
        const QJsonArray children = node.value(QStringLiteral("children")).toArray();
        for (const QJsonValue &child : children) {
            if (child.isObject())
                walkFirefoxBookmarkNode(child.toObject(), nextFolder, acc, depth + 1);
        }
    }
}

void parseHistoryArray(const QJsonArray &entries, ImportAccumulator &acc) {
    for (const QJsonValue &entryVal : entries) {
        if (!entryVal.isObject())
            continue;
        const QJsonObject obj = entryVal.toObject();
        const QString url = obj.value(QStringLiteral("url")).toString(obj.value(QStringLiteral("uri")).toString());
        const QString title = obj.value(QStringLiteral("title")).toString();
        QJsonValue ts = obj.value(QStringLiteral("visitedAt"));
        if (ts.isUndefined() || ts.isNull())
            ts = obj.value(QStringLiteral("visited_at"));
        if (ts.isUndefined() || ts.isNull())
            ts = obj.value(QStringLiteral("lastVisitTime"));
        if (ts.isUndefined() || ts.isNull())
            ts = obj.value(QStringLiteral("visitTime"));
        if (ts.isUndefined() || ts.isNull())
            ts = obj.value(QStringLiteral("timestamp"));
        if (ts.isUndefined() || ts.isNull())
            ts = obj.value(QStringLiteral("date"));
        acc.addHistory(url, title, formatJsonTimestamp(ts));
    }
}

void parseNetscapeHtml(const QString &html, ImportAccumulator &acc) {
    static const QRegularExpression tokenRx(
        QStringLiteral("<(/?)(dl|h3|a)\\b([^>]*)>"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression hrefRx(
        QStringLiteral("\\bhref\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))"),
        QRegularExpression::CaseInsensitiveOption);

    QStringList folderStack;
    QString pendingFolder;
    qsizetype pos = 0;

    while (pos < html.size()) {
        const QRegularExpressionMatch match = tokenRx.match(html, pos);
        if (!match.hasMatch())
            break;

        const bool closing = !match.captured(1).isEmpty();
        const QString tag = match.captured(2).toLower();
        const QString attrs = match.captured(3);
        const qsizetype afterOpen = match.capturedEnd();

        if (tag == QStringLiteral("dl")) {
            if (!closing) {
                folderStack.append(pendingFolder);
                pendingFolder.clear();
            } else if (!folderStack.isEmpty()) {
                folderStack.removeLast();
            }
            pos = afterOpen;
            continue;
        }

        if (tag == QStringLiteral("h3") && !closing) {
            const qsizetype closeIndex = html.indexOf(QStringLiteral("</h3>"), afterOpen, Qt::CaseInsensitive);
            if (closeIndex >= 0) {
                pendingFolder = stripHtmlTags(html.mid(afterOpen, closeIndex - afterOpen));
                pos = closeIndex + 5;
            } else {
                pos = afterOpen;
            }
            continue;
        }

        if (tag == QStringLiteral("a") && !closing) {
            const qsizetype closeIndex = html.indexOf(QStringLiteral("</a>"), afterOpen, Qt::CaseInsensitive);
            const QString title = closeIndex >= 0
                ? stripHtmlTags(html.mid(afterOpen, closeIndex - afterOpen))
                : QString();

            const QRegularExpressionMatch hrefMatch = hrefRx.match(attrs);
            if (hrefMatch.hasMatch()) {
                QString href = hrefMatch.captured(1);
                if (href.isEmpty())
                    href = hrefMatch.captured(2);
                if (href.isEmpty())
                    href = hrefMatch.captured(3);
                href = decodeHtmlEntities(href);

                QStringList nonEmptyFolders;
                for (const QString &segment : folderStack) {
                    if (!segment.isEmpty())
                        nonEmptyFolders.append(segment);
                }
                acc.addBookmark(href, title, nonEmptyFolders.join(QStringLiteral(" / ")));
            }
            pos = closeIndex >= 0 ? closeIndex + 4 : afterOpen;
            continue;
        }

        pos = afterOpen;
    }
}

bool isSqliteFile(const QString &filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray header = file.read(16);
    static const QByteArray kMagic("SQLite format 3\0", 16);
    return header == kMagic;
}

struct SqliteFileStamp {
    bool exists = false;
    qint64 size = 0;
    qint64 modifiedMs = 0;

    bool operator==(const SqliteFileStamp &other) const {
        return exists == other.exists && size == other.size && modifiedMs == other.modifiedMs;
    }
};

constexpr const char *kSqliteSidecarSuffixes[] = {"-wal", "-shm", "-journal"};

SqliteFileStamp statSqliteFile(const QString &path) {
    const QFileInfo info(path);
    if (!info.exists())
        return {};
    return {true, info.size(), info.lastModified().toMSecsSinceEpoch()};
}

QList<SqliteFileStamp> captureSqliteStamps(const QString &sourcePath) {
    QList<SqliteFileStamp> stamps;
    stamps.reserve(4);
    stamps.append(statSqliteFile(sourcePath));
    for (const char *suffix : kSqliteSidecarSuffixes)
        stamps.append(statSqliteFile(sourcePath + QLatin1String(suffix)));
    return stamps;
}

void cleanupSnapshotFiles(const QString &destPath) {
    QFile::remove(destPath);
    for (const char *suffix : kSqliteSidecarSuffixes)
        QFile::remove(destPath + QLatin1String(suffix));
}

bool verifySqliteQuickCheck(const QString &dbPath) {
    const QString connName = QStringLiteral("waypoint-check-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(dbPath);
        if (db.open()) {
            QSqlQuery query(db);
            if (query.exec(QStringLiteral("PRAGMA quick_check(1)")) && query.next())
                ok = (query.value(0).toString().compare(QStringLiteral("ok"), Qt::CaseInsensitive) == 0);
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connName);
    return ok;
}

bool vacuumSqliteSnapshot(const QString &sourcePath, const QString &destPath) {
    cleanupSnapshotFiles(destPath);
    const QString connName = QStringLiteral("waypoint-vacuum-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(sourcePath);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1500"));
        if (db.open()) {
            QSqlQuery query(db);
            if (query.prepare(QStringLiteral("VACUUM INTO ?"))) {
                query.addBindValue(destPath);
                ok = query.exec();
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connName);
    if (!ok || !QFileInfo(destPath).isFile() || QFileInfo(destPath).size() <= 0) {
        cleanupSnapshotFiles(destPath);
        return false;
    }
    return true;
}

bool snapshotSqliteToTempDir(const QString &sourcePath, QTemporaryDir &tempDir, QString *copiedPath, QString *error) {
    if (!tempDir.isValid()) {
        *error = BrowserImport::tr("Could not copy the browser database for safe reading.");
        return false;
    }

    // Fail clearly if any WAL/SHM/journal sidecar exists but cannot be read.
    for (const char *suffix : kSqliteSidecarSuffixes) {
        const QString sidecarPath = sourcePath + QLatin1String(suffix);
        const QFileInfo sidecarInfo(sidecarPath);
        if (sidecarInfo.exists() && (!sidecarInfo.isFile() || !sidecarInfo.isReadable())) {
            *error = BrowserImport::tr("Could not copy the browser database journal files. Close the other browser and try again.");
            return false;
        }
    }

    const QString dest = tempDir.filePath(QStringLiteral("import.sqlite"));

    // Primary strategy: transactionally consistent single-file snapshot via SQLite VACUUM INTO.
    if (vacuumSqliteSnapshot(sourcePath, dest)) {
        *copiedPath = dest;
        return true;
    }

    // Fallback strategy (for example, read-only source directory or exclusive lock):
    // copy main DB and every present sidecar while verifying no concurrent mutation and checking integrity.
    constexpr int kMaxCopyAttempts = 3;
    bool sawConcurrentChange = false;
    bool sawIntegrityFailure = false;

    for (int attempt = 0; attempt < kMaxCopyAttempts; ++attempt) {
        cleanupSnapshotFiles(dest);
        const QList<SqliteFileStamp> before = captureSqliteStamps(sourcePath);

        if (!QFile::copy(sourcePath, dest)) {
            cleanupSnapshotFiles(dest);
            *error = BrowserImport::tr("Could not copy the browser database for safe reading.");
            return false;
        }

        for (qsizetype i = 0; i < 3; ++i) {
            const QString suffix = QLatin1String(kSqliteSidecarSuffixes[i]);
            const QString sidecarSource = sourcePath + suffix;
            const bool existedBefore = before.at(i + 1).exists;
            const bool existsNow = QFileInfo::exists(sidecarSource);
            if (existedBefore || existsNow) {
                if (!QFile::copy(sidecarSource, dest + suffix)) {
                    cleanupSnapshotFiles(dest);
                    *error = BrowserImport::tr("Could not copy the browser database journal files. Close the other browser and try again.");
                    return false;
                }
            }
        }

        const QList<SqliteFileStamp> after = captureSqliteStamps(sourcePath);
        if (before != after) {
            sawConcurrentChange = true;
            cleanupSnapshotFiles(dest);
            continue;
        }

        if (!verifySqliteQuickCheck(dest)) {
            sawIntegrityFailure = true;
            cleanupSnapshotFiles(dest);
            continue;
        }

        *copiedPath = dest;
        return true;
    }

    cleanupSnapshotFiles(dest);
    if (sawConcurrentChange) {
        *error = BrowserImport::tr("The browser database changed while being copied. Close the other browser and try again.");
    } else if (sawIntegrityFailure) {
        *error = BrowserImport::tr("The copied browser database snapshot is inconsistent. Close the other browser and try again.");
    } else {
        *error = BrowserImport::tr("Could not copy the browser database for safe reading.");
    }
    return false;
}

QSet<QString> sqliteTableNames(QSqlDatabase &db) {
    QSet<QString> tables;
    QSqlQuery query(db);
    if (query.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table'"))) {
        while (query.next())
            tables.insert(query.value(0).toString());
    }
    return tables;
}

QSet<QString> sqliteColumnNames(QSqlDatabase &db, const QString &tableName) {
    QSet<QString> columns;
    QSqlQuery query(db);
    if (query.exec(QStringLiteral("PRAGMA table_info(") + tableName + QLatin1Char(')'))) {
        while (query.next())
            columns.insert(query.value(1).toString().toLower());
    }
    return columns;
}

bool readChromeHistoryFromDb(QSqlDatabase &db, ImportAccumulator &acc, QString *error) {
    const QSet<QString> cols = sqliteColumnNames(db, QStringLiteral("urls"));
    if (!cols.contains(QStringLiteral("url"))) {
        *error = BrowserImport::tr("The Chrome history database is missing the expected urls table.");
        return false;
    }
    const bool hasTitle = cols.contains(QStringLiteral("title"));
    const bool hasLastVisit = cols.contains(QStringLiteral("last_visit_time"));
    const QString sql = QStringLiteral("SELECT url, %1, %2 FROM urls %3 LIMIT 10000")
        .arg(hasTitle ? QStringLiteral("title") : QStringLiteral("''"),
             hasLastVisit ? QStringLiteral("last_visit_time") : QStringLiteral("0"),
             hasLastVisit ? QStringLiteral("ORDER BY last_visit_time DESC") : QString());

    QSqlQuery query(db);
    if (!query.exec(sql)) {
        *error = BrowserImport::tr("Could not read Chrome history database.");
        return false;
    }
    while (query.next()) {
        const QString url = query.value(0).toString();
        const QString title = query.value(1).toString();
        const qint64 ts = query.value(2).toLongLong();
        acc.addHistory(url, title, formatChromeTimestamp(ts));
    }
    return true;
}

bool readFirefoxPlacesFromDb(QSqlDatabase &db, const QSet<QString> &tables, ImportAccumulator &acc, QString *error) {
    if (!tables.contains(QStringLiteral("moz_places"))) {
        *error = BrowserImport::tr("The Firefox database is missing the expected places tables.");
        return false;
    }

    if (tables.contains(QStringLiteral("moz_bookmarks"))) {
        QHash<qint64, QPair<qint64, QString>> folders;
        QSqlQuery folderQuery(db);
        if (folderQuery.exec(QStringLiteral("SELECT id, parent, title FROM moz_bookmarks WHERE type = 2"))) {
            while (folderQuery.next()) {
                folders.insert(folderQuery.value(0).toLongLong(),
                    {folderQuery.value(1).toLongLong(), folderQuery.value(2).toString().simplified()});
            }
        }

        const auto resolveFolderPath = [&folders](qint64 parentId) {
            QStringList parts;
            QSet<qint64> visited;
            qint64 current = parentId;
            for (int depth = 0; depth < kMaxFolderDepth && current > 0 && !visited.contains(current); ++depth) {
                visited.insert(current);
                const auto it = folders.constFind(current);
                if (it == folders.constEnd())
                    break;
                const qint64 nextParent = it->first;
                const QString name = it->second;
                if (nextParent == 0 && (name.isEmpty() || name.compare(QStringLiteral("root"), Qt::CaseInsensitive) == 0))
                    break;
                if (!name.isEmpty())
                    parts.prepend(name);
                current = nextParent;
            }
            return parts.join(QStringLiteral(" / "));
        };

        QSqlQuery bookmarkQuery(db);
        if (bookmarkQuery.exec(QStringLiteral(
                "SELECT b.title, p.url, p.title, b.parent "
                "FROM moz_bookmarks b JOIN moz_places p ON b.fk = p.id "
                "WHERE b.type = 1 ORDER BY b.id ASC LIMIT 10000"))) {
            while (bookmarkQuery.next()) {
                const QString bookmarkTitle = bookmarkQuery.value(0).toString().simplified();
                const QString url = bookmarkQuery.value(1).toString();
                const QString placeTitle = bookmarkQuery.value(2).toString().simplified();
                const qint64 parentId = bookmarkQuery.value(3).toLongLong();
                acc.addBookmark(url, bookmarkTitle.isEmpty() ? placeTitle : bookmarkTitle, resolveFolderPath(parentId));
            }
        }
    }

    const QSet<QString> placeCols = sqliteColumnNames(db, QStringLiteral("moz_places"));
    const bool hasTitle = placeCols.contains(QStringLiteral("title"));
    const bool hasLastVisit = placeCols.contains(QStringLiteral("last_visit_date"));
    const bool hasVisitCount = placeCols.contains(QStringLiteral("visit_count"));

    QString whereClause;
    if (hasLastVisit && hasVisitCount)
        whereClause = QStringLiteral("WHERE (last_visit_date IS NOT NULL AND last_visit_date > 0) OR COALESCE(visit_count, 0) > 0");
    else if (hasLastVisit)
        whereClause = QStringLiteral("WHERE last_visit_date IS NOT NULL AND last_visit_date > 0");
    else if (hasVisitCount)
        whereClause = QStringLiteral("WHERE COALESCE(visit_count, 0) > 0");

    const QString sql = QStringLiteral("SELECT url, %1, %2 FROM moz_places %3 %4 LIMIT 10000")
        .arg(hasTitle ? QStringLiteral("title") : QStringLiteral("''"),
             hasLastVisit ? QStringLiteral("last_visit_date") : QStringLiteral("0"),
             whereClause,
             hasLastVisit ? QStringLiteral("ORDER BY COALESCE(last_visit_date, 0) DESC") : QString());

    QSqlQuery historyQuery(db);
    if (!historyQuery.exec(sql)) {
        *error = BrowserImport::tr("Could not read Firefox history database.");
        return false;
    }
    while (historyQuery.next()) {
        const QString url = historyQuery.value(0).toString();
        const QString title = historyQuery.value(1).toString();
        const qint64 ts = historyQuery.value(2).toLongLong();
        acc.addHistory(url, title, formatFirefoxTimestamp(ts));
    }
    return true;
}

bool readSqliteFile(const QString &dbPath, const QString &expectedKind, ImportAccumulator &acc,
                    QString *detectedType, QString *error) {
    QTemporaryDir tempDir;
    QString copiedPath;
    if (!snapshotSqliteToTempDir(dbPath, tempDir, &copiedPath, error))
        return false;

    const QString connName = QStringLiteral("waypoint-import-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(copiedPath);
        if (!db.open()) {
            *error = BrowserImport::tr("Could not open the browser database.");
        } else {
            const QSet<QString> tables = sqliteTableNames(db);
            if (expectedKind == QStringLiteral("firefox") || (expectedKind.isEmpty() && tables.contains(QStringLiteral("moz_places")))) {
                *detectedType = QStringLiteral("firefox-sqlite");
                ok = readFirefoxPlacesFromDb(db, tables, acc, error);
            } else if (expectedKind == QStringLiteral("chromium") || (expectedKind.isEmpty() && tables.contains(QStringLiteral("urls")))) {
                *detectedType = QStringLiteral("chromium-history");
                ok = readChromeHistoryFromDb(db, acc, error);
            } else {
                *error = BrowserImport::tr("Unrecognized SQLite browser database.");
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connName);
    return ok;
}

QString readChromiumProfileDisplayName(const QString &profileDir, const QString &fallback) {
    QFile prefsFile(QDir(profileDir).filePath(QStringLiteral("Preferences")));
    if (!prefsFile.open(QIODevice::ReadOnly))
        return fallback;
    const QJsonDocument doc = QJsonDocument::fromJson(prefsFile.read(2 * 1024 * 1024));
    const QString name = doc.object().value(QStringLiteral("profile")).toObject().value(QStringLiteral("name")).toString().simplified();
    return name.isEmpty() ? fallback : name.left(80);
}

void scanChromiumRoots(const QDir &configDir, const ChromiumFamily *families, qsizetype familyCount,
                       QSet<QString> &seenPaths, QVariantList &sources) {
    if (!configDir.exists())
        return;

    for (qsizetype i = 0; i < familyCount; ++i) {
        const auto &family = families[i];
        const QDir browserRoot(configDir.filePath(QString::fromLatin1(family.relativeConfigPath)));
        if (!browserRoot.exists())
            continue;

        const QStringList subdirs = browserRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &subdir : subdirs) {
            if (subdir != QStringLiteral("Default") && !subdir.startsWith(QStringLiteral("Profile ")))
                continue;
            const QString profilePath = QFileInfo(browserRoot.filePath(subdir)).absoluteFilePath();
            if (seenPaths.contains(profilePath))
                continue;
            const bool hasBookmarks = QFileInfo(QDir(profilePath).filePath(QStringLiteral("Bookmarks"))).isFile();
            const bool hasHistory = QFileInfo(QDir(profilePath).filePath(QStringLiteral("History"))).isFile();
            if (!hasBookmarks && !hasHistory)
                continue;

            seenPaths.insert(profilePath);
            const QString profileName = readChromiumProfileDisplayName(profilePath, subdir);
            const QString browserName = QString::fromLatin1(family.displayName);
            sources.append(QVariantMap{
                {QStringLiteral("id"), QString::fromLatin1(family.idPrefix) + QLatin1Char(':') + subdir},
                {QStringLiteral("browser"), browserName},
                {QStringLiteral("profile"), profileName},
                {QStringLiteral("label"), browserName + QStringLiteral(" (") + profileName + QLatin1Char(')')},
                {QStringLiteral("sourceType"), QStringLiteral("chromium-profile")},
                {QStringLiteral("path"), profilePath},
                {QStringLiteral("hasBookmarks"), hasBookmarks},
                {QStringLiteral("hasHistory"), hasHistory},
            });
        }
    }
}

void scanFirefoxRoot(const QDir &firefoxRoot, QSet<QString> &seenPaths, QVariantList &sources) {
    if (!firefoxRoot.exists())
        return;

    const QStringList subdirs = firefoxRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &subdir : subdirs) {
        const QString profilePath = QFileInfo(firefoxRoot.filePath(subdir)).absoluteFilePath();
        if (seenPaths.contains(profilePath))
            continue;
        if (!QFileInfo(QDir(profilePath).filePath(QStringLiteral("places.sqlite"))).isFile())
            continue;
        seenPaths.insert(profilePath);
        const qsizetype dot = subdir.indexOf(QLatin1Char('.'));
        const QString profileName = (dot >= 0 && dot + 1 < subdir.size()) ? subdir.mid(dot + 1) : subdir;
        sources.append(QVariantMap{
            {QStringLiteral("id"), QStringLiteral("firefox:") + subdir},
            {QStringLiteral("browser"), QStringLiteral("Firefox")},
            {QStringLiteral("profile"), profileName},
            {QStringLiteral("label"), QStringLiteral("Firefox (") + profileName + QLatin1Char(')')},
            {QStringLiteral("sourceType"), QStringLiteral("firefox-profile")},
            {QStringLiteral("path"), profilePath},
            {QStringLiteral("hasBookmarks"), true},
            {QStringLiteral("hasHistory"), true},
        });
    }
}

QVariantMap makeErrorResult(const QString &error, const QString &sourceType = {}) {
    return QVariantMap{
        {QStringLiteral("ok"), false},
        {QStringLiteral("sourceType"), sourceType},
        {QStringLiteral("bookmarks"), QVariantList{}},
        {QStringLiteral("history"), QVariantList{}},
        {QStringLiteral("warnings"), QStringList{}},
        {QStringLiteral("error"), error},
    };
}
} // namespace

BrowserImport::BrowserImport(QObject *parent) : QObject(parent) {}

QVariantList BrowserImport::detectSources(const QString &homeOverride) const {
    const QString home = homeOverride.trimmed().isEmpty()
        ? QDir::homePath()
        : QDir::cleanPath(homeOverride.trimmed());
    if (home.isEmpty())
        return {};

    QVariantList sources;
    QSet<QString> seenPaths;
    const QDir homeDir(home);

    scanChromiumRoots(QDir(homeDir.filePath(QStringLiteral(".config"))),
                      kChromiumFamilies, std::size(kChromiumFamilies), seenPaths, sources);
    scanChromiumRoots(QDir(homeDir.filePath(QStringLiteral("Library/Application Support"))),
                      kMacChromiumFamilies, std::size(kMacChromiumFamilies), seenPaths, sources);

    scanFirefoxRoot(QDir(homeDir.filePath(QStringLiteral(".mozilla/firefox"))), seenPaths, sources);
    scanFirefoxRoot(QDir(homeDir.filePath(QStringLiteral("Library/Application Support/Firefox/Profiles"))),
                    seenPaths, sources);

    return sources;
}

QVariantMap BrowserImport::previewImport(const QString &sourcePath) const {
    const QVariantMap parsed = parseImport(sourcePath);
    return QVariantMap{
        {QStringLiteral("ok"), parsed.value(QStringLiteral("ok")).toBool()},
        {QStringLiteral("sourceType"), parsed.value(QStringLiteral("sourceType")).toString()},
        {QStringLiteral("bookmarkCount"), static_cast<int>(parsed.value(QStringLiteral("bookmarks")).toList().size())},
        {QStringLiteral("historyCount"), static_cast<int>(parsed.value(QStringLiteral("history")).toList().size())},
        {QStringLiteral("warnings"), parsed.value(QStringLiteral("warnings")).toStringList()},
        {QStringLiteral("error"), parsed.value(QStringLiteral("error")).toString()},
    };
}

QVariantMap BrowserImport::parseImport(const QString &sourcePath) const {
    const QString path = resolveLocalPath(sourcePath);
    if (path.isEmpty())
        return makeErrorResult(tr("Choose a browser profile folder or bookmark/history file."));

    const QFileInfo info(path);
    if (!info.exists())
        return makeErrorResult(tr("The selected import path does not exist."));

    ImportAccumulator acc;
    QString sourceType;

    if (info.isDir()) {
        const QDir dir(info.absoluteFilePath());
        const QString firefoxPlaces = dir.filePath(QStringLiteral("places.sqlite"));
        const QString chromeBookmarks = dir.filePath(QStringLiteral("Bookmarks"));
        const QString chromeHistory = dir.filePath(QStringLiteral("History"));

        if (QFileInfo(firefoxPlaces).isFile()) {
            sourceType = QStringLiteral("firefox-profile");
            QString ignoredType;
            QString error;
            if (!readSqliteFile(firefoxPlaces, QStringLiteral("firefox"), acc, &ignoredType, &error))
                return makeErrorResult(error, sourceType);
        } else if (QFileInfo(chromeBookmarks).isFile() || QFileInfo(chromeHistory).isFile()) {
            sourceType = QStringLiteral("chromium-profile");
            bool anyLoaded = false;
            if (QFileInfo(chromeBookmarks).isFile()) {
                QFile file(chromeBookmarks);
                if (file.open(QIODevice::ReadOnly)) {
                    QJsonParseError parseError;
                    const QJsonDocument doc = QJsonDocument::fromJson(file.read(kMaxJsonBytes), &parseError);
                    if (parseError.error == QJsonParseError::NoError && doc.isObject()
                        && doc.object().value(QStringLiteral("roots")).isObject()) {
                        parseChromiumBookmarksObject(doc.object(), acc);
                        anyLoaded = true;
                    } else {
                        acc.warnings.append(tr("Could not parse the profile Bookmarks file."));
                    }
                } else {
                    acc.warnings.append(tr("Could not open the profile Bookmarks file."));
                }
            }
            if (QFileInfo(chromeHistory).isFile()) {
                QString ignoredType;
                QString historyError;
                if (readSqliteFile(chromeHistory, QStringLiteral("chromium"), acc, &ignoredType, &historyError)) {
                    anyLoaded = true;
                } else {
                    acc.warnings.append(historyError);
                }
            }
            if (!anyLoaded)
                return makeErrorResult(tr("Could not read bookmarks or history from this profile folder."), sourceType);
        } else {
            return makeErrorResult(tr("No supported browser profile files were found in this folder."));
        }
    } else if (info.isFile()) {
        const QString filePath = info.absoluteFilePath();
        if (isSqliteFile(filePath)) {
            QString error;
            if (!readSqliteFile(filePath, QString(), acc, &sourceType, &error))
                return makeErrorResult(error, sourceType);
        } else {
            QFile file(filePath);
            if (!file.open(QIODevice::ReadOnly))
                return makeErrorResult(tr("Could not open the selected import file."));

            const QString suffix = info.suffix().toLower();
            const QByteArray raw = file.read(suffix == QStringLiteral("html") || suffix == QStringLiteral("htm")
                ? kMaxHtmlBytes : kMaxJsonBytes);
            const QByteArray trimmedStart = raw.trimmed();

            const bool looksHtml = (suffix == QStringLiteral("html") || suffix == QStringLiteral("htm"))
                || trimmedStart.startsWith("<!DOCTYPE NETSCAPE-Bookmark-file")
                || trimmedStart.startsWith("<!doctype netscape-bookmark-file")
                || trimmedStart.startsWith("<DL")
                || trimmedStart.startsWith("<dl")
                || trimmedStart.startsWith("<HTML")
                || trimmedStart.startsWith("<html");

            if (looksHtml) {
                sourceType = QStringLiteral("netscape-html");
                parseNetscapeHtml(QString::fromUtf8(raw), acc);
            } else if (trimmedStart.startsWith('{') || trimmedStart.startsWith('[')) {
                QJsonParseError parseError;
                const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
                if (parseError.error != QJsonParseError::NoError)
                    return makeErrorResult(tr("Could not parse the JSON import file."));

                if (doc.isArray()) {
                    sourceType = QStringLiteral("json-history");
                    parseHistoryArray(doc.array(), acc);
                } else if (doc.isObject()) {
                    const QJsonObject obj = doc.object();
                    if (obj.value(QStringLiteral("roots")).isObject()) {
                        sourceType = QStringLiteral("chromium-bookmarks");
                        parseChromiumBookmarksObject(obj, acc);
                    } else if (obj.value(QStringLiteral("typeCode")).toInt(0) == 2
                               || obj.value(QStringLiteral("type")).toString() == QStringLiteral("text/x-moz-place-container")
                               || obj.value(QStringLiteral("children")).isArray()) {
                        sourceType = QStringLiteral("firefox-bookmarks");
                        walkFirefoxBookmarkNode(obj, QString(), acc, 0);
                    } else if (obj.value(QStringLiteral("history")).isArray() || obj.value(QStringLiteral("bookmarks")).isArray()) {
                        sourceType = QStringLiteral("json-history");
                        if (obj.value(QStringLiteral("history")).isArray())
                            parseHistoryArray(obj.value(QStringLiteral("history")).toArray(), acc);
                        if (obj.value(QStringLiteral("bookmarks")).isArray()) {
                            for (const QJsonValue &entryVal : obj.value(QStringLiteral("bookmarks")).toArray()) {
                                if (!entryVal.isObject())
                                    continue;
                                const QJsonObject bm = entryVal.toObject();
                                acc.addBookmark(
                                    bm.value(QStringLiteral("url")).toString(bm.value(QStringLiteral("uri")).toString()),
                                    bm.value(QStringLiteral("title")).toString(),
                                    bm.value(QStringLiteral("folder")).toString());
                            }
                        }
                    } else {
                        return makeErrorResult(tr("Unrecognized browser import JSON format."));
                    }
                } else {
                    return makeErrorResult(tr("Unrecognized browser import JSON format."));
                }
            } else {
                return makeErrorResult(tr("Unsupported browser import file format."));
            }
        }
    } else {
        return makeErrorResult(tr("Unsupported browser import path."));
    }

    acc.finalizeWarnings();
    return QVariantMap{
        {QStringLiteral("ok"), true},
        {QStringLiteral("sourceType"), sourceType},
        {QStringLiteral("bookmarks"), acc.bookmarks},
        {QStringLiteral("history"), acc.history},
        {QStringLiteral("warnings"), acc.warnings},
        {QStringLiteral("error"), QString()},
    };
}

namespace {
struct TabListAccumulator {
    QVariantList tabs;
    QSet<QString> seenUrls;
    int skippedCount = 0;

    void addTab(const QString &rawUrl, const QString &rawTitle) {
        const QUrl url = sanitizeWebUrl(rawUrl);
        if (!url.isValid()) {
            if (!rawUrl.trimmed().isEmpty())
                ++skippedCount;
            return;
        }
        const QString canonical = url.toString();
        if (seenUrls.contains(canonical))
            return;
        if (tabs.size() >= kMaxImportedTabs) {
            ++skippedCount;
            return;
        }
        seenUrls.insert(canonical);
        QString cleanTitle = rawTitle.simplified().left(200);
        if (cleanTitle.isEmpty())
            cleanTitle = url.host();
        tabs.append(QVariantMap{
            {QStringLiteral("url"), canonical},
            {QStringLiteral("title"), cleanTitle},
        });
    }
};

void parseTabArray(const QJsonArray &arr, TabListAccumulator &acc) {
    for (const QJsonValue &entryVal : arr) {
        if (entryVal.isString()) {
            acc.addTab(entryVal.toString(), QString());
            continue;
        }
        if (!entryVal.isObject())
            continue;
        const QJsonObject obj = entryVal.toObject();
        const QString url = obj.value(QStringLiteral("url")).toString(obj.value(QStringLiteral("uri")).toString());
        const QString title = obj.value(QStringLiteral("title")).toString();
        acc.addTab(url, title);
    }
}

void parsePlainTextTabList(const QString &text, TabListAccumulator &acc) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const qsizetype pipeIdx = line.indexOf(QLatin1Char('|'));
        if (pipeIdx >= 0) {
            const QString urlPart = line.left(pipeIdx).trimmed();
            const QString titlePart = line.mid(pipeIdx + 1).trimmed();
            acc.addTab(urlPart, titlePart);
        } else {
            acc.addTab(line, QString());
        }
    }
}

QVariantMap makeTabListError(const QString &error, const QString &sourceType = {}) {
    return QVariantMap{
        {QStringLiteral("ok"), false},
        {QStringLiteral("sourceType"), sourceType},
        {QStringLiteral("tabs"), QVariantList{}},
        {QStringLiteral("skippedCount"), 0},
        {QStringLiteral("error"), error},
    };
}
} // namespace

QVariantMap BrowserImport::previewTabList(const QString &filePath) const {
    const QVariantMap parsed = importTabList(filePath);
    return QVariantMap{
        {QStringLiteral("ok"), parsed.value(QStringLiteral("ok")).toBool()},
        {QStringLiteral("sourceType"), parsed.value(QStringLiteral("sourceType")).toString()},
        {QStringLiteral("tabCount"), static_cast<int>(parsed.value(QStringLiteral("tabs")).toList().size())},
        {QStringLiteral("skippedCount"), parsed.value(QStringLiteral("skippedCount")).toInt()},
        {QStringLiteral("error"), parsed.value(QStringLiteral("error")).toString()},
    };
}

QVariantMap BrowserImport::importTabList(const QString &filePath) const {
    const QString path = resolveLocalPath(filePath);
    if (path.isEmpty())
        return makeTabListError(tr("Choose a tab list or reading-list file to import."));

    const QFileInfo info(path);
    if (!info.exists() || !info.isFile())
        return makeTabListError(tr("The selected tab list file does not exist."));

    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return makeTabListError(tr("Could not open the selected tab list file."));

    const QString suffix = info.suffix().toLower();
    const QByteArray raw = file.read(suffix == QStringLiteral("html") || suffix == QStringLiteral("htm")
        ? kMaxHtmlBytes : kMaxJsonBytes);
    const QByteArray trimmedStart = raw.trimmed();
    if (trimmedStart.isEmpty())
        return makeTabListError(tr("The selected tab list file is empty."));

    TabListAccumulator acc;
    QString sourceType;

    const bool looksHtml = (suffix == QStringLiteral("html") || suffix == QStringLiteral("htm"))
        || trimmedStart.startsWith("<!DOCTYPE NETSCAPE-Bookmark-file")
        || trimmedStart.startsWith("<!doctype netscape-bookmark-file")
        || trimmedStart.startsWith("<DL")
        || trimmedStart.startsWith("<dl")
        || trimmedStart.startsWith("<HTML")
        || trimmedStart.startsWith("<html");

    if (looksHtml) {
        sourceType = QStringLiteral("netscape-html");
        ImportAccumulator htmlAcc;
        parseNetscapeHtml(QString::fromUtf8(raw), htmlAcc);
        acc.skippedCount += htmlAcc.skippedUnsafe;
        for (const QVariant &entry : htmlAcc.bookmarks) {
            const QVariantMap map = entry.toMap();
            acc.addTab(map.value(QStringLiteral("url")).toString(), map.value(QStringLiteral("title")).toString());
        }
    } else if (trimmedStart.startsWith('{') || trimmedStart.startsWith('[')) {
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
        if (parseError.error != QJsonParseError::NoError)
            return makeTabListError(tr("Could not parse the JSON tab list file."));

        if (doc.isArray()) {
            sourceType = QStringLiteral("json-tabs");
            parseTabArray(doc.array(), acc);
        } else if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            if (obj.value(QStringLiteral("windows")).isArray()) {
                sourceType = QStringLiteral("firefox-session");
                const QJsonArray windows = obj.value(QStringLiteral("windows")).toArray();
                for (const QJsonValue &winVal : windows) {
                    if (!winVal.isObject())
                        continue;
                    const QJsonArray tabs = winVal.toObject().value(QStringLiteral("tabs")).toArray();
                    for (const QJsonValue &tabVal : tabs) {
                        if (!tabVal.isObject())
                            continue;
                        const QJsonArray entries = tabVal.toObject().value(QStringLiteral("entries")).toArray();
                        if (entries.isEmpty())
                            continue;
                        const QJsonObject lastEntry = entries.last().toObject();
                        acc.addTab(
                            lastEntry.value(QStringLiteral("url")).toString(lastEntry.value(QStringLiteral("uri")).toString()),
                            lastEntry.value(QStringLiteral("title")).toString());
                    }
                }
            } else if (obj.value(QStringLiteral("tabs")).isArray()) {
                sourceType = QStringLiteral("json-tabs");
                parseTabArray(obj.value(QStringLiteral("tabs")).toArray(), acc);
            } else {
                return makeTabListError(tr("Unrecognized JSON tab list format."));
            }
        } else {
            return makeTabListError(tr("Unrecognized JSON tab list format."));
        }
    } else {
        sourceType = QStringLiteral("onetab-text");
        parsePlainTextTabList(QString::fromUtf8(raw), acc);
    }

    return QVariantMap{
        {QStringLiteral("ok"), true},
        {QStringLiteral("sourceType"), sourceType},
        {QStringLiteral("tabs"), acc.tabs},
        {QStringLiteral("skippedCount"), acc.skippedCount},
        {QStringLiteral("error"), QString()},
    };
}
