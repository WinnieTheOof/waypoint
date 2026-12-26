#pragma once

#include "researchgroup.h"
#include <QPointer>
#include <QSettings>
#include <QSet>
#include <QDateTime>
#include <QTimer>

class AgentProviderRegistry;
class ChatHistory;
class Meetings;
class MeetingCalendar;
class ModelPrefs;
class Workspace;

class RoutineScheduler : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList routines READ routines NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY changed)
public:
    explicit RoutineScheduler(Workspace &workspace, const QString &path, bool enabled, QObject *parent = nullptr);

    QVariantList routines() const;
    bool running() const { return !currentId.isEmpty() || research.busy() || synthesis.busy(); }
    QString notice() const { return statusMessage; }
    int pendingCount() const;
    void watchMeetings(Meetings &meetings);
    void watchCalendar(MeetingCalendar &calendar);
    Q_INVOKABLE bool saveAgent(const QString &id, const QString &name, const QString &question,
                               const QString &trigger, const QString &keyword, bool automatic);
    Q_INVOKABLE void dismiss(const QString &id);

    Q_INVOKABLE bool add(const QString &name, const QString &question, const QDateTime &first, int intervalMinutes);
    Q_INVOKABLE bool edit(const QString &id, const QString &name, const QString &question,
                          qint64 expectedNext, qint64 next, int intervalMinutes);
    Q_INVOKABLE void toggle(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void runNow(const QString &id);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void reset();
    void setChatHistory(ChatHistory *history);
    void setModelPrefs(ModelPrefs *prefs);
    void setProviderRegistry(AgentProviderRegistry *registry);

signals:
    void changed();

private:
    Workspace &workspace;
    QPointer<ChatHistory> chatHistory;
    QPointer<ModelPrefs> modelPrefs;
    QPointer<AgentProviderRegistry> providerRegistry;
    QSettings settings;
    QTimer timer;
    ResearchGroup research;
    Backend synthesis;
    QVariantList entries;
    // Review cards survive restart. Permission to dispatch a particular match does not.
    QSet<QString> queuedAgents;
    QString currentId;
    QString statusMessage;
    bool enabled;
    bool writingFailed = false;

    qsizetype indexOf(const QString &id) const;
    bool persist(const QVariantList *previous = nullptr);
    bool canDispatch(const QVariantMap &row) const;
    void matchEvent(const QString &trigger, const QString &sourceId, const QString &text);
    void arm();
    void runDue();
    void start(qsizetype index, bool scheduled);
    void finish(const QString &state, const QString &answer);
};
