#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <functional>

class SiteDataManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString profileDirectory READ profileDirectory CONSTANT)
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)

public:
    explicit SiteDataManager(const QString &profileDirectory = {}, bool privateMode = false,
                             QObject *parent = nullptr);

    QString profileDirectory() const { return m_profileDirectory; }
    bool privateMode() const { return m_privateMode; }

    Q_INVOKABLE void attachProfile(QObject *profile);
    Q_INVOKABLE QVariantMap storageSummary(const QString &profileDir = {}) const;
    Q_INVOKABLE bool clearWebEngineData(QObject *profileObj, bool httpCache, bool cookies, bool visitedLinks);
    Q_INVOKABLE QVariantMap resetLocalProfileData(const QString &profileDir, const QVariantMap &scopes);
    Q_INVOKABLE QVariantMap exportSupportLog(const QString &destinationPathOrDir,
                                             const QVariantMap &diagnostics = {}) const;

    void registerResetHandler(const QString &scope, std::function<void()> handler);

    static QString formatBytes(qint64 bytes);
    static QString sanitizeString(const QString &input);

signals:
    void dataChanged();

private:
    struct CategoryStats {
        qint64 bytes = 0;
        int files = 0;
    };

    static void accumulatePath(const QString &path, CategoryStats *stats);
    static QVariantMap categoryToMap(const CategoryStats &stats);
    static bool isSensitiveKey(const QString &key);
    static QVariant sanitizeVariant(const QVariant &value);
    static void writeSanitizedMarkdown(QString *out, const QVariantMap &map, int indent);

    QString storageRoot(const QString &target) const;
    QString m_storagePath;
    QString m_profileDirectory;
    bool m_privateMode = false;
    QHash<QString, QList<std::function<void()>>> m_resetHandlers;
};
