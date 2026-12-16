#include "modelprefs.h"
#include "agentprovider.h"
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

QString normalizeProviderKey(const QString &providerId) {
    const QString normalized = AgentProvider::normalizeProviderId(providerId);
    return normalized.isEmpty() ? AgentProvider::defaultProviderId() : normalized;
}
} // namespace

ModelPrefs::ModelPrefs(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent), inMemoryOnly(privateMode || profileDirectory.trimmed().isEmpty()) {
    if (!inMemoryOnly) {
        settings = std::make_unique<QSettings>(
            QDir(profileDirectory).filePath(QStringLiteral("models.ini")), QSettings::IniFormat);
    }
}

QString ModelPrefs::defaultsPrefix(const QString &providerId) {
    const QString id = normalizeProviderKey(providerId);
    if (id == AgentProvider::defaultProviderId())
        return QStringLiteral("defaults/");
    return QStringLiteral("providers/") + id + QStringLiteral("/defaults/");
}

QString ModelPrefs::chatPrefix(const QString &providerId, const QString &chatId) {
    const QString id = normalizeProviderKey(providerId);
    if (id == AgentProvider::defaultProviderId())
        return QStringLiteral("chats/") + chatId + QLatin1Char('/');
    return QStringLiteral("providers/") + id + QStringLiteral("/chats/") + chatId + QLatin1Char('/');
}

QVariantMap ModelPrefs::defaults() const {
    return defaultsForProvider(AgentProvider::defaultProviderId());
}

QVariantMap ModelPrefs::defaultsForProvider(const QString &providerId) const {
    const QString id = normalizeProviderKey(providerId);
    QVariantMap raw;
    if (inMemoryOnly || !settings) {
        raw = memoryDefaultsByProvider.value(id);
    } else {
        const QString prefix = defaultsPrefix(id);
        raw[QStringLiteral("model")] = settings->value(prefix + QStringLiteral("model")).toString();
        raw[QStringLiteral("effort")] = settings->value(prefix + QStringLiteral("effort")).toString();
    }
    const auto normalized = normalizeModelOptions(raw);
    return {
        {QStringLiteral("model"), normalized.value(QStringLiteral("model")).toString()},
        {QStringLiteral("effort"), AgentProvider::supportsEffort(id)
             ? normalized.value(QStringLiteral("effort")).toString()
             : QString()}
    };
}

bool ModelPrefs::saveDefaults(const QVariantMap &options) {
    return saveDefaultsForProvider(AgentProvider::defaultProviderId(), options);
}

bool ModelPrefs::saveDefaultsForProvider(const QString &providerId, const QVariantMap &options) {
    const QString id = normalizeProviderKey(providerId);
    const auto normalized = normalizeModelOptions(options);
    const auto model = normalized.value(QStringLiteral("model")).toString();
    const auto effort = AgentProvider::supportsEffort(id)
        ? normalized.value(QStringLiteral("effort")).toString()
        : QString();
    if (inMemoryOnly || !settings) {
        memoryDefaultsByProvider.insert(id, {{QStringLiteral("model"), model}, {QStringLiteral("effort"), effort}});
        emit changed();
        return true;
    }
    const QString prefix = defaultsPrefix(id);
    if (model.isEmpty())
        settings->remove(prefix + QStringLiteral("model"));
    else
        settings->setValue(prefix + QStringLiteral("model"), model);
    if (effort.isEmpty())
        settings->remove(prefix + QStringLiteral("effort"));
    else
        settings->setValue(prefix + QStringLiteral("effort"), effort);
    return syncSettings();
}

QVariantMap ModelPrefs::chatOptions(const QString &chatId) const {
    return chatOptionsForProvider(chatId, AgentProvider::defaultProviderId());
}

QVariantMap ModelPrefs::chatOptionsForProvider(const QString &chatId, const QString &providerId) const {
    if (!validChatId(chatId))
        return {};
    const QString id = normalizeProviderKey(providerId);
    QVariantMap raw;
    if (inMemoryOnly || !settings) {
        raw = memoryChatsByProvider.value(id).value(chatId);
    } else {
        const QString prefix = chatPrefix(id, chatId);
        raw[QStringLiteral("model")] = settings->value(prefix + QStringLiteral("model")).toString();
        raw[QStringLiteral("effort")] = settings->value(prefix + QStringLiteral("effort")).toString();
    }
    auto normalized = normalizeModelOptions(raw);
    if (!AgentProvider::supportsEffort(id))
        normalized.remove(QStringLiteral("effort"));
    return normalized;
}

bool ModelPrefs::hasChatOptions(const QString &chatId) const {
    return hasChatOptionsForProvider(chatId, AgentProvider::defaultProviderId());
}

bool ModelPrefs::hasChatOptionsForProvider(const QString &chatId, const QString &providerId) const {
    return !chatOptionsForProvider(chatId, providerId).isEmpty();
}

bool ModelPrefs::saveChatOptions(const QString &chatId, const QVariantMap &options) {
    return saveChatOptionsForProvider(chatId, AgentProvider::defaultProviderId(), options);
}

bool ModelPrefs::saveChatOptionsForProvider(const QString &chatId, const QString &providerId,
                                            const QVariantMap &options) {
    if (!validChatId(chatId))
        return false;
    const QString id = normalizeProviderKey(providerId);
    auto normalized = normalizeModelOptions(options);
    if (!AgentProvider::supportsEffort(id))
        normalized.remove(QStringLiteral("effort"));
    if (normalized.isEmpty())
        return clearChatOptionsForProvider(chatId, id);
    if (inMemoryOnly || !settings) {
        memoryChatsByProvider[id].insert(chatId, normalized);
        emit changed();
        return true;
    }
    const QString prefix = chatPrefix(id, chatId);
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
    return clearChatOptionsForProvider(chatId, AgentProvider::defaultProviderId());
}

bool ModelPrefs::clearChatOptionsForProvider(const QString &chatId, const QString &providerId) {
    if (!validChatId(chatId))
        return false;
    const QString id = normalizeProviderKey(providerId);
    if (inMemoryOnly || !settings) {
        if (memoryChatsByProvider[id].remove(chatId) > 0)
            emit changed();
        return true;
    }
    const QString prefix = chatPrefix(id, chatId);
    const bool existed = settings->contains(prefix + QStringLiteral("model"))
        || settings->contains(prefix + QStringLiteral("effort"));
    if (!existed)
        return true;
    settings->remove(prefix + QStringLiteral("model"));
    settings->remove(prefix + QStringLiteral("effort"));
    return syncSettings();
}

QVariantMap ModelPrefs::effectiveOptions(const QString &chatId) const {
    return effectiveOptionsForProvider(chatId, AgentProvider::defaultProviderId());
}

QVariantMap ModelPrefs::effectiveOptionsForProvider(const QString &chatId, const QString &providerId) const {
    const QString id = normalizeProviderKey(providerId);
    auto effective = defaultsForProvider(id);
    const auto overrideOptions = chatOptionsForProvider(chatId, id);
    if (overrideOptions.contains(QStringLiteral("model")))
        effective[QStringLiteral("model")] = overrideOptions.value(QStringLiteral("model")).toString();
    if (AgentProvider::supportsEffort(id) && overrideOptions.contains(QStringLiteral("effort")))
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
    memoryDefaultsByProvider.clear();
    memoryChatsByProvider.clear();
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
