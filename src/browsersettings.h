#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

class BrowserSettings : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString searchEngine READ searchEngine WRITE setSearchEngine NOTIFY changed)
    Q_PROPERTY(QString customSearchUrl READ customSearchUrl WRITE setCustomSearchUrl NOTIFY changed)
    Q_PROPERTY(QString customSearchUrlError READ customSearchUrlError NOTIFY changed)
    Q_PROPERTY(QVariantList searchEngines READ searchEngines CONSTANT)
    Q_PROPERTY(QString startupBehavior READ startupBehavior WRITE setStartupBehavior NOTIFY changed)
    Q_PROPERTY(QString homepage READ homepage WRITE setHomepage NOTIFY changed)
    Q_PROPERTY(QString homepageError READ homepageError NOTIFY changed)
    Q_PROPERTY(int idleTabSuspendMinutes READ idleTabSuspendMinutes WRITE setIdleTabSuspendMinutes NOTIFY changed)
    Q_PROPERTY(QString profileAccentColor READ profileAccentColor WRITE setProfileAccentColor NOTIFY changed)
    Q_PROPERTY(QVariantMap shortcuts READ shortcuts NOTIFY changed)
    Q_PROPERTY(QString shortcutError READ shortcutError NOTIFY changed)
    Q_PROPERTY(QStringList hiddenSidebarItems READ hiddenSidebarItems WRITE setHiddenSidebarItems NOTIFY changed)
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)

public:
    explicit BrowserSettings(const QString &profileDirectory = {}, bool privateMode = false, QObject *parent = nullptr);

    QString searchEngine() const;
    Q_INVOKABLE void setSearchEngine(const QString &engineId);

    QString customSearchUrl() const;
    Q_INVOKABLE void setCustomSearchUrl(const QString &urlTemplate);
    QString customSearchUrlError() const;

    QVariantList searchEngines() const;
    Q_INVOKABLE QUrl searchUrl(const QString &query) const;

    QString startupBehavior() const;
    Q_INVOKABLE void setStartupBehavior(const QString &behavior);

    QString homepage() const;
    Q_INVOKABLE void setHomepage(const QString &url);
    QString homepageError() const;

    int idleTabSuspendMinutes() const;
    Q_INVOKABLE void setIdleTabSuspendMinutes(int minutes);

    QString profileAccentColor() const;
    Q_INVOKABLE void setProfileAccentColor(const QString &hexColor);

    QVariantMap shortcuts() const;
    Q_INVOKABLE QVariantList shortcutEntries() const;
    Q_INVOKABLE QString shortcut(const QString &action) const;
    Q_INVOKABLE bool setShortcut(const QString &action, const QString &sequence);
    Q_INVOKABLE void resetShortcuts();
    Q_INVOKABLE QString shortcutError() const;

    QStringList hiddenSidebarItems() const;
    Q_INVOKABLE void setHiddenSidebarItems(const QStringList &items);
    Q_INVOKABLE bool isSidebarItemHidden(const QString &itemId) const;
    Q_INVOKABLE void setSidebarItemHidden(const QString &itemId, bool hidden);

    Q_INVOKABLE QVariantList searchSettings(const QString &query) const;
    Q_INVOKABLE QVariantMap defaultBrowserStatus() const;
    Q_INVOKABLE QVariantMap setAsDefaultBrowser() const;
    Q_INVOKABLE void reset();

    bool privateMode() const;

signals:
    void changed();

private:
    void loadFromDisk();
    void persist() const;
    static bool isValidSearchEngine(const QString &engineId);
    static bool isValidSearchTemplate(const QString &urlTemplate);
    static bool isValidStartupBehavior(const QString &behavior);
    static bool isValidHomepage(const QString &url, QString *normalized = nullptr);
    static QString normalizeShortcut(const QString &sequence);
    static QStringList normalizeHiddenSidebarItems(const QStringList &items);

    QString m_settingsPath;
    bool m_privateMode = false;
    QString m_searchEngine;
    QString m_customSearchUrl;
    QString m_customSearchUrlError;
    QString m_startupBehavior;
    QString m_homepage;
    QString m_homepageError;
    int m_idleTabSuspendMinutes = 30;
    QString m_profileAccentColor;
    QHash<QString, QString> m_shortcuts;
    QString m_shortcutError;
    QStringList m_hiddenSidebarItems;
};
