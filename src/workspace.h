#pragma once

#include <QObject>
#include <QPointer>
#include <QSettings>
#include <QUrl>
#include <QVariantList>

class BrowserSettings;

class Workspace : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList bookmarks READ bookmarks NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    Q_PROPERTY(QVariantList workflows READ workflows NOTIFY changed)
    Q_PROPERTY(QVariantMap memories READ memories NOTIFY memoryChanged)
    Q_PROPERTY(QVariantList runs READ runs NOTIFY changed)
    Q_PROPERTY(QVariantList savedDelegations READ savedDelegations NOTIFY savedDelegationsChanged)
    Q_PROPERTY(QVariantList reports READ reports NOTIFY changed)
    Q_PROPERTY(QStringList session READ session WRITE saveSession NOTIFY changed)
    Q_PROPERTY(QVariantList sessionTabs READ sessionTabs WRITE saveSessionTabs NOTIFY changed)
    Q_PROPERTY(QVariantList companions READ companions NOTIFY changed)
    Q_PROPERTY(QString selectedCompanion READ selectedCompanion NOTIFY changed)
    Q_PROPERTY(QString instructions READ instructions WRITE saveInstructions NOTIFY changed)
    Q_PROPERTY(QString downloadDirectory READ downloadDirectory NOTIFY downloadPreferencesChanged)
    Q_PROPERTY(QUrl downloadFolder READ downloadFolder NOTIFY downloadPreferencesChanged)
    Q_PROPERTY(bool askDownloadLocation READ askDownloadLocation WRITE setAskDownloadLocation NOTIFY downloadPreferencesChanged)
    Q_PROPERTY(QVariantList downloadHistory READ downloadHistory NOTIFY downloadHistoryChanged)
    Q_PROPERTY(QVariantList sitePermissions READ sitePermissions NOTIFY sitePermissionsChanged)
    Q_PROPERTY(QVariantMap browserPermissions READ browserPermissions NOTIFY browserPermissionsChanged)
public:
    explicit Workspace(const QString &settingsPath = {}, QObject *parent = nullptr);

    QVariantList bookmarks() const;
    QVariantList history() const;
    QVariantList reports() const;
    QVariantList runs() const;
    QVariantList savedDelegations() const;
    QVariantList workflows() const;
    QVariantMap memories() const;
    QStringList session() const;
    QVariantList sessionTabs() const;
    QString instructions() const;
    QVariantList companions() const;
    QString selectedCompanion() const;
    QString downloadDirectory() const;
    QUrl downloadFolder() const;
    bool askDownloadLocation() const;
    void setAskDownloadLocation(bool ask);
    QVariantList downloadHistory() const;
    QVariantList sitePermissions() const;
    QVariantMap browserPermissions() const;
    static QVariantMap normalizeBrowserPermissions(const QVariantMap &permissions);
    Q_INVOKABLE QVariantMap defaultBrowserPermissions() const;
    Q_INVOKABLE QVariantMap autonomousPermissions(const QVariantMap &permissions, bool includeWorkers) const;
    Q_INVOKABLE QString browserOrigin(const QUrl &url) const;
    Q_INVOKABLE bool saveBrowserPermissions(const QVariantMap &permissions);
    Q_INVOKABLE QString browserActionDecision(const QVariantMap &permissions, const QVariantMap &action,
                                               const QVariantList &controls) const;
    Q_INVOKABLE QStringList requestedSites(const QString &goal) const;
    Q_INVOKABLE bool beginSession();
    Q_INVOKABLE void finishSession();
    void saveSession(const QStringList &urls);
    void saveSessionTabs(const QVariantList &tabs);
    void saveInstructions(const QString &text);

    Q_INVOKABLE QUrl destination(const QString &text) const;
    Q_INVOKABLE bool sameOrigin(const QUrl &left, const QUrl &right) const;
    Q_INVOKABLE QString researchScript(bool selectionOnly = false, bool includeLinks = true) const;
    Q_INVOKABLE QVariantMap documentExcerpt(const QUrl &fileUrl) const;
    Q_INVOKABLE QVariantMap folderExcerpt(const QUrl &folderUrl) const;
    Q_INVOKABLE int importBookmarks(const QVariantList &entries);
    Q_INVOKABLE int importHistory(const QVariantList &entries);
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void clearSitePermissions();
    Q_INVOKABLE void clearDownloadHistory();
    Q_INVOKABLE void clearReports();
    Q_INVOKABLE void reset();
    void setBrowserSettings(BrowserSettings *browserSettings);
    void setPrivateMode(bool enabled);
    Q_INVOKABLE bool isMeetingPage(const QUrl &url) const;
    Q_INVOKABLE bool isWebUrl(const QUrl &url) const;
    Q_INVOKABLE bool isBookmarked(const QUrl &url) const;
    Q_INVOKABLE void toggleBookmark(const QUrl &url, const QString &title);
    Q_INVOKABLE void visit(const QUrl &url, const QString &title);
    Q_INVOKABLE bool saveWorkflow(const QString &title, const QString &goal, const QString &mode,
                                  const QString &scope = {}, const QString &id = {});
    Q_INVOKABLE bool removeWorkflow(const QString &id);
    Q_INVOKABLE QString memory(const QString &companion = {}) const;
    Q_INVOKABLE QString memoryContext(const QString &companion) const;
    Q_INVOKABLE bool saveMemory(const QString &companion, const QString &text);
    Q_INVOKABLE void selectCompanion(const QString &name);
    Q_INVOKABLE void saveCompanion(const QString &name, const QString &instructions);
    Q_INVOKABLE void recordRun(const QString &goal, const QString &mode, const QString &state, const QString &result,
                              const QString &chatId = {});
    void recordRoutineRun(const QVariantMap &routine, const QString &result, const QString &chatId = {});
    Q_INVOKABLE QString saveDelegation(const QString &id, const QVariantMap &plan);
    Q_INVOKABLE void forgetDelegations(const QString &id, bool byChat = false);
    void saveMeetingReport(const QString &meetingId, const QString &title, const QString &body);
    void removeMeetingReport(const QString &meetingId);
    Q_INVOKABLE void saveReport(const QString &title, const QString &body, const QString &chatId = {},
                                const QVariantMap &table = {});
    Q_INVOKABLE bool updateReportTable(const QString &title, const QString &date, const QVariantMap &table);
    Q_INVOKABLE QString pageScript(const QVariantMap &action = {}, const QString &snapshot = {}) const;
    Q_INVOKABLE QString workerScript() const;
    Q_INVOKABLE QString pageControlDescription(const QVariantMap &action, const QVariantList &controls) const;
    Q_INVOKABLE QString exportReport(const QString &title, const QString &body, bool pdf = false,
                                     const QVariantMap &table = {}) const;
    Q_INVOKABLE QString exportReportHtml(const QString &title, const QString &body,
                                         const QVariantMap &table = {}) const;
    Q_INVOKABLE QString exportReportSlides(const QString &title, const QString &body,
                                           const QVariantMap &table = {}) const;
    Q_INVOKABLE QString tableText(const QVariantMap &table) const;
    Q_INVOKABLE QString tableCsv(const QVariantMap &table) const;
    Q_INVOKABLE QString exportTable(const QVariantMap &table) const;
    Q_INVOKABLE bool setDownloadFolder(const QUrl &folder = {});
    Q_INVOKABLE QUrl suggestedDownloadFile(const QString &name, const QStringList &reserved) const;
    Q_INVOKABLE QVariantMap downloadTarget(const QUrl &file) const;
    Q_INVOKABLE QVariantMap recordDownload(const QString &directory, const QString &name, const QString &state, bool keep);
    Q_INVOKABLE void forgetDownload(const QString &id);
    Q_INVOKABLE bool canRememberSitePermission(int type) const;
    Q_INVOKABLE QString sitePermission(const QUrl &origin, int type) const;
    Q_INVOKABLE bool setSitePermission(const QUrl &origin, int type, const QString &decision);
    Q_INVOKABLE QVariantMap tokenUsage(int days, const QString &chatId = {}) const;
    Q_INVOKABLE void recordTokenUsage(const QString &category, const QString &chatId, const QVariantMap &usage);
    Q_INVOKABLE void copy(const QString &text) const;
signals:
    void changed();
    void memoryChanged();
    void savedDelegationsChanged();
    void downloadPreferencesChanged();
    void downloadHistoryChanged();
    void sitePermissionsChanged();
    void browserPermissionsChanged();
    void tokenUsageChanged();
private:
    QVariantList normalizedSessionTabs(const QVariantList &tabs) const;
    QSettings settings;
    QPointer<BrowserSettings> m_browserSettings;
    bool m_privateMode = false;
    bool hasCompanion(const QString &name) const;
    void remember(const QString &key, const QVariantMap &entry, int maximum);
};
