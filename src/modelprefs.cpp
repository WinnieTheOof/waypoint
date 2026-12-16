#include "modelprefs.h"
#include "codexcatalog.h"

#include <QDir>
#include <QFile>
#include <QLatin1Char>
#include <QLatin1String>
#include <QRegularExpression>

namespace {
const QRegularExpression chatIdPattern(QStringLiteral(R"(\A[A-Za-z0-9._-]{1,120}\z)"));

bool validChatId(const QString &chatId) {
    return !chatId.isEmpty() && chatId != QLatin1String(".") && chatId != QLatin1String("..")
        && chatIdPattern.match(chatId).hasMatch();
}
} // namespace

ModelPrefs::ModelPrefs(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent), inMemoryOnly(privateMode || profileDirectory.trimmed().isEmpty()) {
    if (!inMemoryOnly) {
        settings = std::make_unique<QSettings>(
            QDir(profileDirectory).filePath(QStringLiteral("models.ini")), QSettings::IniFormat);
    }
}

QVariantMap ModelPrefs::defaults() const {
    QVariantMap raw;
    if (inMemoryOnly || !settings) {
        raw = memoryDefaults;
    } else {
        raw[QStringLiteral("model")] = settings->value(QStringLiteral("defaults/model")).toString();
        raw[QStringLiteral("effort")] = settings->value(QStringLiteral("defaults/effort")).toString();
    }
    const auto normalized = normalizeModelOptions(raw);
    return {
        {QStringLiteral("model"), normalized.value(QStringLiteral("model")).toString()},
        {QStringLiteral("effort"), normalized.value(QStringLiteral("effort")).toString()}
    };
}

bool ModelPrefs::saveDefaults(const QVariantMap &options) {
    const auto normalized = normalizeModelOptions(options);
    const auto model = normalized.value(QStringLiteral("model")).toString();
    const auto effort = normalized.value(QStringLiteral("effort")).toString();
    if (inMemoryOnly || !settings) {
        memoryDefaults = {{QStringLiteral("model"), model}, {QStringLiteral("effort"), effort}};
        emit changed();
        return true;
    }
    if (model.isEmpty())
        settings->remove(QStringLiteral("defaults/model"));
    else
        settings->setValue(QStringLiteral("defaults/model"), model);
    if (effort.isEmpty())
        settings->remove(QStringLiteral("defaults/effort"));
    else
        settings->setValue(QStringLiteral("defaults/effort"), effort);
    return syncSettings();
}

QVariantMap ModelPrefs::chatOptions(const QString &chatId) const {
    if (!validChatId(chatId))
        return {};
    if (inMemoryOnly || !settings)
        return normalizeModelOptions(memoryChats.value(chatId));
    const QString prefix = QStringLiteral("chats/") + chatId + QLatin1Char('/');
    return normalizeModelOptions({
        {QStringLiteral("model"), settings->value(prefix + QStringLiteral("model")).toString()},
        {QStringLiteral("effort"), settings->value(prefix + QStringLiteral("effort")).toString()}
    });
}

bool ModelPrefs::hasChatOptions(const QString &chatId) const {
    return !chatOptions(chatId).isEmpty();
}

bool ModelPrefs::saveChatOptions(const QString &chatId, const QVariantMap &options) {
    if (!validChatId(chatId))
        return false;
    const auto normalized = normalizeModelOptions(options);
    if (normalized.isEmpty())
        return clearChatOptions(chatId);
    if (inMemoryOnly || !settings) {
        memoryChats.insert(chatId, normalized);
        emit changed();
        return true;
    }
    const QString prefix = QStringLiteral("chats/") + chatId + QLatin1Char('/');
    if (normalized.contains(QStringLiteral("model")))
        settings->setValue(prefix + QStringLiteral("model"), normalized.value(QStringLiteral("model")).toString());
    else
        settings->remove(prefix + QStringLiteral("model"));
    if (normalized.contains(QStringLiteral("effort")))
        settings->setValue(prefix + QStringLiteral("effort"), normalized.value(QStringLiteral("effort")).toString());
    else
        settings->remove(prefix + QStringLiteral("effort"));
    return syncSettings();
}

bool ModelPrefs::clearChatOptions(const QString &chatId) {
    if (!validChatId(chatId))
        return false;
    if (inMemoryOnly || !settings) {
        if (memoryChats.remove(chatId) > 0)
            emit changed();
        return true;
    }
    const QString prefix = QStringLiteral("chats/") + chatId + QLatin1Char('/');
    const bool existed = settings->contains(prefix + QStringLiteral("model"))
        || settings->contains(prefix + QStringLiteral("effort"));
    if (!existed)
        return true;
    settings->remove(prefix + QStringLiteral("model"));
    settings->remove(prefix + QStringLiteral("effort"));
    return syncSettings();
}

QVariantMap ModelPrefs::effectiveOptions(const QString &chatId) const {
    auto effective = defaults();
    const auto overrideOptions = chatOptions(chatId);
    if (overrideOptions.contains(QStringLiteral("model")))
        effective[QStringLiteral("model")] = overrideOptions.value(QStringLiteral("model")).toString();
    if (overrideOptions.contains(QStringLiteral("effort")))
        effective[QStringLiteral("effort")] = overrideOptions.value(QStringLiteral("effort")).toString();
    return effective;
}

bool ModelPrefs::syncSettings() {
    if (!settings)
        return false;
    settings->sync();
    if (settings->status() != QSettings::NoError)
        return false;
    emit changed();
    return true;
}

void ModelPrefs::reset() {
    memoryDefaults.clear();
    memoryChats.clear();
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
