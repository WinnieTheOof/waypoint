#pragma once

#include <QHash>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QVariantMap>
#include <memory>

class ModelPrefs : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap defaults READ defaults NOTIFY changed)
    Q_PROPERTY(bool privateMode READ isPrivateMode CONSTANT)

public:
    explicit ModelPrefs(const QString &profileDirectory = {}, bool privateMode = false, QObject *parent = nullptr);

    QVariantMap defaults() const;
    bool isPrivateMode() const { return inMemoryOnly; }
    Q_INVOKABLE bool saveDefaults(const QVariantMap &options);
    Q_INVOKABLE QVariantMap chatOptions(const QString &chatId) const;
    Q_INVOKABLE bool hasChatOptions(const QString &chatId) const;
    Q_INVOKABLE bool saveChatOptions(const QString &chatId, const QVariantMap &options);
    Q_INVOKABLE bool clearChatOptions(const QString &chatId);
    Q_INVOKABLE QVariantMap effectiveOptions(const QString &chatId) const;
    Q_INVOKABLE QVariantMap defaultsForProvider(const QString &providerId) const;
    Q_INVOKABLE bool saveDefaultsForProvider(const QString &providerId, const QVariantMap &options);
    Q_INVOKABLE QVariantMap chatOptionsForProvider(const QString &chatId, const QString &providerId) const;
    Q_INVOKABLE bool hasChatOptionsForProvider(const QString &chatId, const QString &providerId) const;
    Q_INVOKABLE bool saveChatOptionsForProvider(const QString &chatId, const QString &providerId,
                                                const QVariantMap &options);
    Q_INVOKABLE bool clearChatOptionsForProvider(const QString &chatId, const QString &providerId);
    Q_INVOKABLE QVariantMap effectiveOptionsForProvider(const QString &chatId, const QString &providerId) const;
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    std::unique_ptr<QSettings> settings;
    bool inMemoryOnly = false;
    QHash<QString, QVariantMap> memoryDefaultsByProvider;
    QHash<QString, QHash<QString, QVariantMap>> memoryChatsByProvider;

    bool syncSettings();
    static QString defaultsPrefix(const QString &providerId);
    static QString chatPrefix(const QString &providerId, const QString &chatId);
};
