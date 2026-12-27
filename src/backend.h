#pragma once

#include "operatesession.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

class AgentProviderRegistry;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool allowCodexSessionConfig MEMBER allowCodexSessionConfig)
    Q_PROPERTY(QString answer READ answer NOTIFY changed)
    Q_PROPERTY(QString findText READ findText NOTIFY changed)
    Q_PROPERTY(QUrl proposal READ proposal NOTIFY changed)
    Q_PROPERTY(QJsonArray assignments READ assignments NOTIFY changed)
    Q_PROPERTY(QString route READ route NOTIFY changed)
    Q_PROPERTY(QVariantList batchedActions READ batchedActions NOTIFY completed)
    Q_PROPERTY(QJsonObject action READ action NOTIFY changed)
    Q_PROPERTY(QVariantMap resultTable READ resultTable NOTIFY changed)
    Q_PROPERTY(QVariantMap onboardingDraft READ onboardingDraft NOTIFY changed)
    Q_PROPERTY(bool succeeded READ succeeded NOTIFY changed)
    Q_PROPERTY(QString provider READ provider NOTIFY changed)
    Q_PROPERTY(QString activity READ activity NOTIFY changed)
    Q_PROPERTY(int elapsedSeconds READ elapsedSeconds NOTIFY changed)

public:
    explicit Backend(QObject *parent = nullptr);
    ~Backend() override;
    void setProviderRegistry(AgentProviderRegistry *registry);
    static void setDefaultProviderRegistry(AgentProviderRegistry *registry);
    bool busy() const { return session.busy() || process.state() != QProcess::NotRunning || !activeReply.isNull(); }
    QString findText() const { return pageSearch; }
    QJsonArray assignments() const { return browserAssignments; }
    QString route() const { return responseRoute; }
    QVariantList batchedActions() const { return followUps; }
    QJsonObject action() const { return pageAction; }
    QVariantMap resultTable() const { return tableData; }
    QVariantMap onboardingDraft() const { return onboardingData; }
    bool succeeded() const { return validReply; }
    QString answer() const { return response; }
    QUrl proposal() const { return nextPage; }
    QString provider() const { return activeProviderId; }
    QString activity() const { return activityText; }
    int elapsedSeconds() const { return elapsedSecs; }

    Q_INVOKABLE static QUrl address(const QString &input);
    Q_INVOKABLE void ask(const QString &question, const QUrl &page, const QString &content);
    Q_INVOKABLE void askWithContext(const QJsonObject &request);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void prewarmOperateSession(const QJsonObject &request);
    Q_INVOKABLE void endOperateSession();
    Q_INVOKABLE void clearProposal();

signals:
    void changed();
    void completed();
    void tokenUsage(const QString &category, const QString &chatId, const QVariantMap &usage);

private:
    QTemporaryDir directory;
    QProcess process;
    OperateSession session;
    QNetworkAccessManager networkManager;
    QPointer<QNetworkReply> activeReply;
    QPointer<AgentProviderRegistry> providerRegistry;
    static QPointer<AgentProviderRegistry> defaultProviderRegistry;
    bool allowCodexSessionConfig = false;
    AgentProvider::Invocation fallback;
    QByteArray unsupportedKey;
    QVariantList followUps;
    QByteArray snapshotHash, httpKey;
    QJsonArray history;
    QTimer httpIdle;
    QElapsedTimer httpClock;
    void prepareTurn(const QJsonObject &request, bool prewarm);
    void clearHistory();
    void startOneShot(const AgentProvider::Invocation &invocation);
    void startHttpRequest(const QString &providerId, const QString &endpoint, const QString &model,
                          const QString &apiKey, const QString &prompt, const QByteArray &schemaBytes,
                          int timeoutMs, const QString &instructions);
    void handleHttpFinished(QNetworkReply *reply);
    void finishTurn();
    QTimer timeout;
    QTimer elapsedTimer;
    QString response;
    QString activityText;
    int elapsedSecs = 0;
    int searchCount = 0;
    QSet<int> countedSearchSteps;
    QUrl nextPage;
    QByteArray pendingPrompt;
    QByteArray httpBuffer;
    bool httpTruncated = false;
    QString activeApiKey;
    QString pageSearch;
    QJsonObject pageAction;
    QJsonArray browserAssignments;
    QString responseRoute;
    QVariantMap tableData;
    QVariantMap onboardingData;
    QSet<QString> tableSourceUrls;
    bool onboardingMode = false;
    bool expectsTable = false;
    bool restrictTableSources = false;
    bool validReply = false;
    bool cancelled = false;
    bool timedOut = false;
    bool antigravityResultReceived = false;
    QString usageCategory;
    QString usageChat;
    QString activeProviderId;
    QString replyFilePath;
    QByteArray stdoutBuffer;
    bool stdoutTruncated = false;
    QByteArray antigravityResultLine;
    QByteArray eventLine;
    QJsonObject reportedUsage;
    bool discardEventLine = false;
    void readEvents();
    void handleAntigravityEvent(const QJsonObject &event);
    void setActivity(const QString &text);
    void applyStructuredReply(const QJsonObject &reply);
};
