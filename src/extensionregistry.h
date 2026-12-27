#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class QQuickWebEngineProfile;

class ExtensionRegistry : public QObject {
    Q_OBJECT
    friend class ExtensionsTests;
    Q_PROPERTY(QVariantList extensions READ extensions NOTIFY changed)
    Q_PROPERTY(bool nativeLoaderSupported READ nativeLoaderSupported CONSTANT)
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)
    Q_PROPERTY(int pendingEngineOperations READ pendingEngineOperations NOTIFY changed)

public:
    explicit ExtensionRegistry(const QString &profileDirectory = {}, bool privateMode = false, QObject *parent = nullptr);

    QVariantList extensions() const;
    bool nativeLoaderSupported() const;
    bool privateMode() const { return m_privateMode; }
    QString lastError() const { return m_lastError; }
    int pendingEngineOperations() const;

    Q_INVOKABLE void attachProfile(QObject *profileObject);
    Q_INVOKABLE QVariantMap inspectManifest(const QString &directoryPath) const;
    Q_INVOKABLE QVariantMap installUnpacked(const QString &directoryPath);
    Q_INVOKABLE bool setEnabled(const QString &extensionId, bool enabled);
    Q_INVOKABLE bool removeExtension(const QString &extensionId);
    Q_INVOKABLE void syncToEngine();
    Q_INVOKABLE void reset();
    Q_INVOKABLE QString extensionPageUrl(const QString &extensionId, const QString &surface) const;

signals:
    void changed();

private:
    struct ExtensionRecord {
        QString id;
        QString name;
        QString version;
        QString description;
        int manifestVersion = 3;
        QString path;
        QStringList permissions;
        QStringList hostPermissions;
        QString actionPopup;
        QString popupPath;
        QString sidePanelPath;
        QString optionsPath;
        QVariantList commands;
        QString webEngineId;
        bool enabled = true;
        bool loadRequested = false;
        bool loadedInEngine = false;
        QString engineStatus;
    };

    void loadFromDisk();
    void persist() const;
    int findIndex(const QString &extensionId) const;
    void applyRecordToEngine(ExtensionRecord &rec);
    void unloadFromEngine(const ExtensionRecord &rec);

    QString m_settingsPath;
    bool m_privateMode = false;
    QString m_lastError;
    QList<ExtensionRecord> m_extensions;
    QPointer<QQuickWebEngineProfile> m_profile;
    QPointer<QObject> m_connectedManager;
    int m_pendingUnloads = 0;
};
