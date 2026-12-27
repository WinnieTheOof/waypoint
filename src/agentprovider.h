#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class AgentProvider {
public:
    struct Invocation {
        QString providerId;
        QString program;
        QStringList arguments;
        QByteArray stdinPayload;
        QProcessEnvironment environment;
        QString replyFilePath;
        int timeoutMs = 120000;
        bool valid = false;
        QString error;
    };

    struct ParsedReply {
        bool ok = false;
        QJsonObject reply;
        QJsonObject usage;
        QString error;
    };

    static QString defaultProviderId();
    static QString normalizeProviderId(const QString &providerId);
    static bool isKnownProvider(const QString &providerId);
    static bool isHttpProvider(const QString &providerId);
    static QStringList cliProviderIds();
    static QStringList httpProviderIds();
    static QStringList providerIds();
    static QString displayName(const QString &providerId);
    static QString shortName(const QString &providerId);
    static QString resolveExecutable(const QString &command);
    static QString binaryName(const QString &providerId);
    static QString loginHint(const QString &providerId);
    static QString defaultHttpEndpoint(const QString &providerId);
    static QString defaultHttpModel(const QString &providerId);
    static bool isLoopbackHost(const QString &host);
    static bool isValidHttpEndpoint(const QString &endpointUrl, QString *errorOut = nullptr);
    static bool requiresApiKeyForEndpoint(const QString &providerId, const QString &endpointUrl);
    static bool supportsLiveWebSearch(const QString &providerId);
    static bool supportsModelDiscovery(const QString &providerId);
    static bool supportsEffort(const QString &providerId);
    static bool supportsJsonSchema(const QString &providerId);
    static bool isInstalled(const QString &providerId);

    static QVariantMap providerInfo(const QString &providerId);
    static QVariantList availableProviders();
    static QVariantList curatedModelsForProvider(const QString &providerId);
    static QVariantList supportedEffortsForProvider(const QString &providerId);

    static QProcessEnvironment sanitizedEnvironment();
    static QStringList codexServerArguments();
    static bool codexConfigPresent();
    static Invocation prepareInvocation(const QString &providerId, const QString &prompt,
                                        const QByteArray &schemaBytes, const QString &schemaFilePath,
                                        const QString &replyFilePath, bool research,
                                        const QString &model, const QString &effort);
    static QJsonObject extractJsonObjectFromText(const QString &text);
    static ParsedReply parseStdoutReply(const QString &providerId, const QByteArray &stdoutData);
    static ParsedReply parseHttpReply(const QString &providerId, const QByteArray &body);
    static QString startErrorMessage(const QString &providerId);
    static QString failureErrorMessage(const QString &providerId);
    static QString unreadableReplyMessage(const QString &providerId);
};

class AgentProviderRegistry : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList providers READ providers NOTIFY changed)
    Q_PROPERTY(QString activeProvider READ activeProvider WRITE setActiveProvider NOTIFY changed)
    Q_PROPERTY(QString activeProviderName READ activeProviderName NOTIFY changed)
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool codexConfigPresent READ codexConfigPresent NOTIFY changed)
    Q_PROPERTY(bool allowCodexSessionConfig READ allowCodexSessionConfig WRITE setAllowCodexSessionConfig NOTIFY changed)
    Q_PROPERTY(bool setupDeferred READ setupDeferred NOTIFY changed)
    Q_PROPERTY(bool needsOnboarding READ needsOnboarding NOTIFY changed)
    Q_PROPERTY(bool shouldAutoPromptOnboarding READ shouldAutoPromptOnboarding NOTIFY changed)
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)
    Q_PROPERTY(QString httpConfigError READ httpConfigError NOTIFY changed)

public:
    struct HttpCredentials {
        QString endpoint;
        QString model;
        QString apiKey;
        bool valid = false;
        QString error;
    };

    explicit AgentProviderRegistry(const QString &profileDirectory = {}, bool privateMode = false,
                                   QObject *parent = nullptr);

    QVariantList providers() const;
    QString activeProvider() const;
    QString activeProviderName() const;
    bool configured() const;
    bool codexConfigPresent() const { return !m_privateMode && AgentProvider::codexConfigPresent(); }
    bool allowCodexSessionConfig() const { return m_allowCodexSessionConfig; }
    void setAllowCodexSessionConfig(bool allowed);
    bool setupDeferred() const { return m_setupDeferred; }
    bool needsOnboarding() const;
    bool shouldAutoPromptOnboarding() const;
    bool privateMode() const;
    QString httpConfigError() const { return m_httpConfigError; }

    // C++-only accessor for Backend (never exposed to QML).
    HttpCredentials resolveHttpCredentials(const QString &providerId, const QString &modelOverride = {}) const;

    Q_INVOKABLE void refreshAvailability();
    Q_INVOKABLE bool setActiveProvider(const QString &providerId);
    Q_INVOKABLE bool deferSetup();
    Q_INVOKABLE bool completeOnboarding(const QString &providerId);
    Q_INVOKABLE bool configureHttpProvider(const QString &providerId, const QString &endpointUrl,
                                           const QString &modelId, const QString &apiKey = {},
                                           bool clearApiKey = false);
    Q_INVOKABLE QVariantMap httpProviderConfig(const QString &providerId) const;
    Q_INVOKABLE bool clearHttpApiKey(const QString &providerId);
    Q_INVOKABLE QVariantMap providerDetails(const QString &providerId) const;
    Q_INVOKABLE QVariantList modelsForProvider(const QString &providerId) const;
    Q_INVOKABLE QVariantList effortsForProvider(const QString &providerId) const;
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    struct HttpProviderEntry {
        QString endpoint;
        QString model;
        bool configured = false;
    };

    void loadFromDisk();
    void loadSecretsFromDisk();
    void persist() const;
    void persistSecrets() const;
    void rebuildCachedProviders();
    bool isHttpProviderReady(const QString &providerId) const;

    QString m_settingsPath;
    QString m_secretsPath;
    bool m_privateMode = false;
    QString m_activeProvider;
    bool m_configured = false;
    bool m_setupDeferred = false;
    bool m_allowCodexSessionConfig = false;
    QString m_httpConfigError;
    QHash<QString, HttpProviderEntry> m_httpConfigs;
    QHash<QString, QString> m_httpApiKeys;
    QVariantList m_cachedProviders;
};
