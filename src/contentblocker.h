#pragma once

#include <QAtomicInt>
#include <QNetworkAccessManager>
#include <memory>
#include <QList>
#include <QPointer>
#include <QReadWriteLock>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QWebEngineUrlRequestInterceptor>

class QQuickWebEngineProfile;

class ContentBlocker : public QWebEngineUrlRequestInterceptor {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool cosmeticEnabled READ cosmeticEnabled WRITE setCosmeticEnabled NOTIFY changed)
    Q_PROPERTY(QStringList allowlistedHosts READ allowlistedHosts NOTIFY changed)
    Q_PROPERTY(QVariantList filterLists READ filterLists NOTIFY changed)
    Q_PROPERTY(QStringList customRules READ customRules NOTIFY changed)
    Q_PROPERTY(int blockedCount READ blockedCount NOTIFY statsChanged)

public:
    explicit ContentBlocker(const QString &profileDirectory = {}, bool privateMode = false,
                            QObject *parent = nullptr);
    ~ContentBlocker() override;

    bool enabled() const;
    void setEnabled(bool enabled);

    bool cosmeticEnabled() const;
    void setCosmeticEnabled(bool enabled);

    QStringList allowlistedHosts() const;
    QVariantList filterLists() const;
    QStringList customRules() const;
    int blockedCount() const;

    Q_INVOKABLE bool shouldBlock(const QUrl &requestUrl, const QUrl &firstPartyUrl = {}) const;
    Q_INVOKABLE QString cosmeticCssForHost(const QString &host) const;
    Q_INVOKABLE void attachToProfile(QObject *profileObj);
    Q_INVOKABLE void setHostAllowlisted(const QString &host, bool allowed);
    Q_INVOKABLE bool isHostAllowlisted(const QString &host) const;
    Q_INVOKABLE bool setFilterListEnabled(const QString &id, bool enabled);
    Q_INVOKABLE bool addCustomRule(const QString &rule);
    Q_INVOKABLE bool removeCustomRule(const QString &rule);
    Q_INVOKABLE bool addSubscription(const QString &name, const QString &url);
    Q_INVOKABLE bool refreshSubscription(const QString &id);
    static bool validSubscriptionUrl(const QString &url);
    Q_INVOKABLE bool importFilterList(const QString &name, const QString &text);
    Q_INVOKABLE bool removeFilterList(const QString &id);
    Q_INVOKABLE void resetBlockedCount();
    Q_INVOKABLE void reset();

    void interceptRequest(QWebEngineUrlRequestInfo &info) override;

signals:
    void changed();
    void statsChanged();

private:
    struct CompiledRules;
    struct FilterListEntry {
        QString url;
        QString lastError;
        bool updating = false;
        std::shared_ptr<CompiledRules> cached;
        QString id;
        QString name;
        bool enabled = true;
        bool builtIn = false;
        QString updatedAt;
        QString text;
        int ruleCount = 0;
    };

    struct NetworkRule {
        bool isException = false;
        QString domain;
        QRegularExpression urlPattern;
        bool hasUrlPattern = false;
        bool thirdPartyOnly = false;
        bool firstPartyOnly = false;
        QStringList includeDomains;
        QStringList excludeDomains;
    };

    struct CosmeticRule {
        bool isException = false;
        QString selector;
        QStringList includeDomains;
        QStringList excludeDomains;
    };

    struct CompiledRules {
        QSet<QString> blockedDomains;
        QSet<QString> exceptionDomains;
        QList<NetworkRule> networkRules;
        QList<NetworkRule> exceptionRules;
        QList<CosmeticRule> cosmeticHideRules;
        QList<CosmeticRule> cosmeticExceptionRules;
    };

    void finishSubscription(const QString &id, const QString &error, const FilterListEntry &result);
    QNetworkAccessManager m_network;
    void loadSettings();
    void saveSettings() const;
    void rebuildRulesLocked();
    static int parseRulesInto(const QString &text, CompiledRules *compiled);
    static bool parseSingleRule(const QString &rawLine, CompiledRules *compiled);
    static bool matchesNetworkRule(const NetworkRule &rule, const QUrl &requestUrl,
                                   const QString &requestHost, const QString &requestUrlString,
                                   const QString &firstPartyHost);
    static bool matchesDomainSet(const QString &host, const QSet<QString> &domains);
    static bool matchesDomainConstraints(const QString &host, const QStringList &includeDomains,
                                         const QStringList &excludeDomains);
    static bool hostMatchesDomain(const QString &host, const QString &domain);
    static bool isLocalOrExemptHost(const QString &host);
    static bool isThirdParty(const QString &requestHost, const QString &firstPartyHost);
    static QString normalizeHost(const QString &input);
    static QString defaultFilterListText();
    QString buildCosmeticScriptSourceLocked() const;
    void syncProfileScripts(QQuickWebEngineProfile *profile, const QString &source) const;
    void syncAllProfiles();

    QString m_profileDirectory;
    bool m_privateMode = false;

    mutable QReadWriteLock m_lock;
    bool m_enabled = true;
    bool m_cosmeticEnabled = true;
    QStringList m_allowlistedHosts;
    QStringList m_customRules;
    QList<FilterListEntry> m_filterLists;
    CompiledRules m_compiled;

    QAtomicInt m_blockedCount{0};
    QList<QPointer<QQuickWebEngineProfile>> m_profiles;
};
