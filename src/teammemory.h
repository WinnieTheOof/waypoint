#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QUuid>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

struct TeamMemoryPolicy {
    bool regularProfile = false;
    bool optedIn = false;
    bool manualAllowed = false; // from scoped policy preview, checked again by server
    bool autoAllowed = false;
    bool canShare() const { return regularProfile && optedIn && manualAllowed; }
};

struct TeamMemoryScope {
    QString team, project, category;
    QString audienceLabel() const;
};

struct MeetingInsight {
    QString text, excerpt;
    qint64 timestamp = 0;
    double confidence = 0;
    bool sensitive = true;
};

struct TeamMemoryDraft {
    static TeamMemoryDraft prepare(const MeetingInsight &insight, const TeamMemoryScope &scope,
                                   const QString &sessionUser, qint64 expiresAt);

    TeamMemoryScope scope;
    QString text, localExcerpt, author, owner;
    qint64 sourceTimestamp = 0, expiresAt = 0;
    double confidence = 0;
    bool sensitive = true;
    QUuid sourceRef = QUuid::createUuid();
    QUuid publicationId = QUuid::createUuid();

    QString audienceLabel() const { return QStringLiteral("Private"); }
    bool needsReview() const;
};

// Isolated transport. A null reply means local denial. Consume only successful
// recheck responses for agent context, never a cached search hit.
class TeamMemoryClient {
public:
    TeamMemoryClient(QUrl endpoint, QByteArray token);
    TeamMemoryPolicy policy;
    QNetworkReply *permissions(const TeamMemoryScope &scope);
    QNetworkReply *publish(const TeamMemoryDraft &draft, bool confirmed);
    QNetworkReply *search(const TeamMemoryScope &scope, const QString &query = {});
    QNetworkReply *correct(const QUuid &id, int revision, const QString &text,
                           bool confirmed, bool sensitive);
    QNetworkReply *supersede(const QUuid &id, int revision, const TeamMemoryDraft &draft,
                             bool confirmed);
    QNetworkReply *remove(const QUuid &id, int revision);
    QNetworkReply *recheck(const QUuid &id, int revision);

private:
    QNetworkReply *post(const QString &action, const QJsonObject &body);
    QNetworkAccessManager network;
    QUrl base;
    QByteArray bearer;
};

// QML-facing controller for private draft review and audience-labeled team
// memory retrieval. Strictly disabled in private windows; never exposes raw
// session tokens to QML; never auto-publishes.
class TeamMemoryController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)
    Q_PROPERTY(QString endpointUrl READ endpointUrl NOTIFY connectionChanged)
    Q_PROPERTY(QString teamId READ teamId NOTIFY connectionChanged)
    Q_PROPERTY(QString projectId READ projectId NOTIFY connectionChanged)
    Q_PROPERTY(bool personalOptIn READ personalOptIn NOTIFY connectionChanged)
    Q_PROPERTY(bool autoPublish READ autoPublish CONSTANT)
    Q_PROPERTY(bool hasSessionToken READ hasSessionToken NOTIFY connectionChanged)
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectionChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY stateChanged)
    Q_PROPERTY(bool hasDraft READ hasDraft NOTIFY draftChanged)
    Q_PROPERTY(QVariantMap currentDraft READ currentDraft NOTIFY draftChanged)
    Q_PROPERTY(QVariantList sharedItems READ sharedItems NOTIFY itemsChanged)
    Q_PROPERTY(QVariantList recheckedItems READ recheckedItems NOTIFY recheckCompleted)
    Q_PROPERTY(QStringList categories READ categories CONSTANT)

public:
    TeamMemoryController(const QString &profileDirectory, bool privateWindow,
                         QObject *parent = nullptr);
    ~TeamMemoryController() override;

    bool privateMode() const { return m_privateMode; }
    QString endpointUrl() const { return m_endpointUrl; }
    QString teamId() const { return m_teamId; }
    QString projectId() const { return m_projectId; }
    bool personalOptIn() const { return m_personalOptIn; }
    bool autoPublish() const { return false; }
    bool hasSessionToken() const { return !m_sessionToken.isEmpty(); }
    bool isConnected() const;
    bool busy() const { return m_busy; }
    QString statusMessage() const { return m_statusMessage; }
    QString lastError() const { return m_lastError; }
    bool hasDraft() const { return m_hasDraft; }
    QVariantMap currentDraft() const;
    QVariantList sharedItems() const { return m_sharedItems; }
    QVariantList recheckedItems() const { return m_recheckedItems; }
    QStringList categories() const;

    Q_INVOKABLE bool configureConnection(const QString &endpointUrl,
                                         const QString &teamId,
                                         const QString &projectId,
                                         const QString &sessionToken,
                                         bool clearToken,
                                         bool personalOptIn);

    Q_INVOKABLE bool prepareMeetingDraft(const QString &meetingId,
                                         const QString &meetingTitle,
                                         qint64 sourceTimestamp,
                                         const QString &proposedText,
                                         const QString &category,
                                         const QString &owner,
                                         const QString &audienceLabel,
                                         double confidence,
                                         bool sensitive);

    Q_INVOKABLE bool updateDraft(const QString &text,
                                 const QString &category,
                                 const QString &owner,
                                 const QString &audienceLabel);

    Q_INVOKABLE void discardDraft();
    Q_INVOKABLE bool confirmPublishDraft();
    Q_INVOKABLE bool refreshItems(const QString &query = {}, const QString &category = {});
    Q_INVOKABLE bool correctItem(const QString &itemId, int expectedRevision,
                                 const QString &newText);
    Q_INVOKABLE bool deleteItem(const QString &itemId, int expectedRevision);
    Q_INVOKABLE bool recheckForAgent(const QVariantList &itemIds);
    Q_INVOKABLE void disconnectAndClear();

signals:
    void connectionChanged();
    void stateChanged();
    void draftChanged();
    void itemsChanged();
    void recheckCompleted();
    void publishFinished(bool ok, const QVariantMap &item, const QString &error);
    void refreshFinished(bool ok, const QString &error);
    void correctFinished(bool ok, const QVariantMap &item, const QString &error);
    void deleteFinished(bool ok, const QString &itemId, const QString &error);
    void recheckFinished(bool ok, const QVariantList &items, const QString &error);

private:
    void loadConfig();
    bool saveConfig() const;
    bool saveSessionToken() const;
    void removeSessionTokenFile() const;
    void rebuildClient();
    void setBusy(bool value);
    void setError(const QString &message);
    void setStatus(const QString &message);
    void upsertSharedItem(const QVariantMap &item);
    QString computedDraftAudienceLabel() const;
    QString draftWarningMessage() const;
    bool draftReadyForPublish() const;

    QString m_profileDirectory;
    QString m_configPath;
    QString m_sessionPath;
    bool m_privateMode = false;

    QString m_endpointUrl;
    QString m_teamId;
    QString m_projectId;
    bool m_personalOptIn = false;
    QByteArray m_sessionToken;

    std::unique_ptr<TeamMemoryClient> m_client;
    quint64 m_requestEpoch = 0;

    bool m_busy = false;
    QString m_statusMessage;
    QString m_lastError;

    bool m_hasDraft = false;
    TeamMemoryDraft m_draft;
    QString m_draftSourceRefDisplay;
    QString m_draftMeetingTitle;
    QString m_draftLocalExcerpt;
    QString m_draftAudienceLabel;

    QVariantList m_sharedItems;
    QVariantList m_recheckedItems;
};
