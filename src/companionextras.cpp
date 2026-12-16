#include "companionextras.h"
#include "documentattachments.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>
#include <QTextBoundaryFinder>
#include <QUuid>
#include <QVariantList>

namespace {
constexpr qsizetype maxCompanionNameLength = 60;
constexpr qsizetype maxFilesPerCompanion = 10;
constexpr qsizetype maxStoredExcerptChars = 8000;
constexpr qsizetype maxFilesContextChars = 8000;
constexpr int maxBadgeGraphemes = 4;
constexpr qsizetype maxBadgeCodeUnits = 32;

QString normalizeCompanionName(const QString &companion) {
    return companion.simplified().left(maxCompanionNameLength);
}

QString storageKey(const QString &normalizedName) {
    return QStringLiteral("companions/") + QString::fromLatin1(normalizedName.toUtf8().toHex());
}

bool validBadge(const QString &badge) {
    if (badge.size() > maxBadgeCodeUnits)
        return false;
    for (const QChar ch : badge) {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7F)
            return false;
    }
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, badge);
    int graphemes = 0;
    while (finder.toNextBoundary() != -1) {
        if (++graphemes > maxBadgeGraphemes)
            return false;
    }
    return true;
}

bool validHexColor(const QString &color) {
    static const QRegularExpression hexColorRe(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    return hexColorRe.match(color).hasMatch();
}

QVariantList normalizedFiles(const QVariantList &rawFiles) {
    QVariantList result;
    for (const QVariant &item : rawFiles) {
        if (result.size() >= maxFilesPerCompanion)
            break;
        const QVariantMap file = item.toMap();
        const QString id = file.value(QStringLiteral("id")).toString();
        const QString name = file.value(QStringLiteral("name")).toString();
        const QString path = file.value(QStringLiteral("path")).toString();
        const QString excerpt = file.value(QStringLiteral("excerpt")).toString();
        const QString kind = file.value(QStringLiteral("kind")).toString();
        if (id.isEmpty() || name.isEmpty() || excerpt.isEmpty())
            continue;
        result.append(QVariantMap{
            {"id", id},
            {"name", name.left(200)},
            {"path", path.left(4000)},
            {"excerpt", excerpt.left(maxStoredExcerptChars)},
            {"kind", kind.left(32)}
        });
    }
    return result;
}
}

CompanionExtras::CompanionExtras(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent), privateMode(privateMode) {
    if (!privateMode && !profileDirectory.trimmed().isEmpty()) {
        const QString path = QDir(profileDirectory).filePath(QStringLiteral("companions.ini"));
        settings = std::make_unique<QSettings>(path, QSettings::IniFormat);
    }
}

QVariantMap CompanionExtras::loadEntry(const QString &normalizedName) const {
    if (normalizedName.isEmpty())
        return {};
    if (privateMode || !settings)
        return memoryStore.value(normalizedName);
    return settings->value(storageKey(normalizedName)).toMap();
}

bool CompanionExtras::saveEntry(const QString &normalizedName, const QVariantMap &entry) {
    if (normalizedName.isEmpty())
        return false;
    if (privateMode || !settings) {
        memoryStore.insert(normalizedName, entry);
        emit changed();
        return true;
    }
    settings->setValue(storageKey(normalizedName), entry);
    settings->sync();
    if (settings->status() != QSettings::NoError)
        return false;
    emit changed();
    return true;
}

bool CompanionExtras::eraseEntry(const QString &normalizedName) {
    if (normalizedName.isEmpty())
        return false;
    if (privateMode || !settings) {
        if (memoryStore.remove(normalizedName) == 0)
            return false;
        emit changed();
        return true;
    }
    const QString key = storageKey(normalizedName);
    if (!settings->contains(key))
        return false;
    settings->remove(key);
    settings->sync();
    if (settings->status() != QSettings::NoError)
        return false;
    emit changed();
    return true;
}

QVariantMap CompanionExtras::profile(const QString &companion) const {
    const QString name = normalizeCompanionName(companion);
    if (name.isEmpty()) {
        return {
            {"name", QString()},
            {"badge", QString()},
            {"color", QString()},
            {"files", QVariantList{}}
        };
    }
    const QVariantMap stored = loadEntry(name);
    return {
        {"name", name},
        {"badge", stored.value(QStringLiteral("badge")).toString()},
        {"color", stored.value(QStringLiteral("color")).toString()},
        {"files", normalizedFiles(stored.value(QStringLiteral("files")).toList())}
    };
}

bool CompanionExtras::setAvatar(const QString &companion, const QString &badge, const QString &color) {
    const QString name = normalizeCompanionName(companion);
    if (name.isEmpty())
        return false;
    const QString trimmedBadge = badge.trimmed();
    const QString trimmedColor = color.trimmed();
    if (!validBadge(trimmedBadge) || !validHexColor(trimmedColor))
        return false;

    QVariantMap entry = profile(name);
    entry[QStringLiteral("badge")] = trimmedBadge;
    entry[QStringLiteral("color")] = trimmedColor.toLower();
    return saveEntry(name, entry);
}

QVariantMap CompanionExtras::addFile(const QString &companion, const QUrl &fileUrl) {
    const QString name = normalizeCompanionName(companion);
    if (name.isEmpty())
        return {{"ok", false}, {"error", tr("Choose a companion first.")}};

    if (!fileUrl.isLocalFile() || !fileUrl.host().isEmpty())
        return {{"ok", false}, {"error", DocumentAttachments::tr("Choose a local text document.")}};

    const QFileInfo info(fileUrl.toLocalFile());
    const QVariantMap extracted = (info.exists() && info.isDir())
        ? DocumentAttachments::readFolder(fileUrl)
        : DocumentAttachments::readFile(fileUrl);
    if (!extracted.value(QStringLiteral("ok")).toBool())
        return {{"ok", false}, {"error", extracted.value(QStringLiteral("error")).toString()}};

    QVariantMap entry = profile(name);
    QVariantList files = entry.value(QStringLiteral("files")).toList();

    const QString resolvedPath = extracted.value(QStringLiteral("path")).toString().left(4000);
    qsizetype existingIndex = -1;
    for (qsizetype i = 0; i < files.size(); ++i) {
        if (files.at(i).toMap().value(QStringLiteral("path")).toString() == resolvedPath) {
            existingIndex = i;
            break;
        }
    }
    if (existingIndex < 0 && files.size() >= maxFilesPerCompanion)
        return {{"ok", false}, {"error", tr("A companion can have up to 10 reference files.")}};

    const QString fileId = existingIndex >= 0
        ? files.at(existingIndex).toMap().value(QStringLiteral("id")).toString()
        : QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QVariantMap record{
        {"id", fileId},
        {"name", extracted.value(QStringLiteral("name")).toString().left(200)},
        {"path", resolvedPath},
        {"excerpt", extracted.value(QStringLiteral("excerpt")).toString().left(maxStoredExcerptChars)},
        {"kind", extracted.value(QStringLiteral("kind")).toString().left(32)}
    };
    if (existingIndex >= 0)
        files[existingIndex] = record;
    else
        files.append(record);

    entry[QStringLiteral("files")] = files;
    if (!saveEntry(name, entry))
        return {{"ok", false}, {"error", DocumentAttachments::tr("Could not read %1.").arg(record.value(QStringLiteral("name")).toString())}};

    QVariantMap result = record;
    result[QStringLiteral("ok")] = true;
    result[QStringLiteral("truncated")] = extracted.value(QStringLiteral("truncated")).toBool();
    return result;
}

bool CompanionExtras::removeFile(const QString &companion, const QString &fileId) {
    const QString name = normalizeCompanionName(companion);
    if (name.isEmpty() || fileId.trimmed().isEmpty())
        return false;
    QVariantMap entry = profile(name);
    QVariantList files = entry.value(QStringLiteral("files")).toList();
    const qsizetype before = files.size();
    files.removeIf([&fileId](const QVariant &item) {
        return item.toMap().value(QStringLiteral("id")).toString() == fileId;
    });
    if (files.size() == before)
        return false;
    entry[QStringLiteral("files")] = files;
    return saveEntry(name, entry);
}

QString CompanionExtras::filesContext(const QString &companion) const {
    const QVariantMap entry = profile(companion);
    const QVariantList files = entry.value(QStringLiteral("files")).toList();
    if (files.isEmpty())
        return {};

    QStringList sections;
    qsizetype total = 0;
    for (const QVariant &item : files) {
        const QVariantMap file = item.toMap();
        const QString fileName = file.value(QStringLiteral("name")).toString().trimmed();
        const QString excerpt = file.value(QStringLiteral("excerpt")).toString().trimmed();
        if (fileName.isEmpty() || excerpt.isEmpty())
            continue;
        const QString header = QStringLiteral("[%1]\n").arg(fileName);
        const qsizetype separatorLen = sections.isEmpty() ? 0 : 2;
        const qsizetype remaining = maxFilesContextChars - total - separatorLen;
        if (remaining <= header.size())
            break;
        const QString body = excerpt.left(remaining - header.size());
        sections.append(header + body);
        total += separatorLen + header.size() + body.size();
        if (total >= maxFilesContextChars)
            break;
    }
    return sections.join(QStringLiteral("\n\n")).left(maxFilesContextChars);
}

bool CompanionExtras::clearCompanion(const QString &companion) {
    const QString name = normalizeCompanionName(companion);
    return eraseEntry(name);
}

void CompanionExtras::reset() {
    memoryStore.clear();
    if (settings) {
        const QString path = settings->fileName();
        settings->clear();
        settings->sync();
        settings.reset();
        if (!path.isEmpty())
            QFile::remove(path);
        settings = std::make_unique<QSettings>(path, QSettings::IniFormat);
    }
    emit changed();
}
