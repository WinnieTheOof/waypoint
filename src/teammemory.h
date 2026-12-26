#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUuid>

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
