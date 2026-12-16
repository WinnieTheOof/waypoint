#pragma once

#include <QMap>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QUrl>
#include <QVariantMap>
#include <memory>

class CompanionExtras : public QObject {
    Q_OBJECT
public:
    explicit CompanionExtras(const QString &profileDirectory = {}, bool privateMode = false,
                             QObject *parent = nullptr);

    Q_INVOKABLE QVariantMap profile(const QString &companion) const;
    Q_INVOKABLE bool setAvatar(const QString &companion, const QString &badge, const QString &color);
    Q_INVOKABLE QVariantMap addFile(const QString &companion, const QUrl &fileUrl);
    Q_INVOKABLE bool removeFile(const QString &companion, const QString &fileId);
    Q_INVOKABLE QString filesContext(const QString &companion) const;
    Q_INVOKABLE bool clearCompanion(const QString &companion);
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    QVariantMap loadEntry(const QString &normalizedName) const;
    bool saveEntry(const QString &normalizedName, const QVariantMap &entry);
    bool eraseEntry(const QString &normalizedName);

    const bool privateMode;
    std::unique_ptr<QSettings> settings;
    QMap<QString, QVariantMap> memoryStore;
};
