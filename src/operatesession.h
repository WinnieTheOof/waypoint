#pragma once

#include "agentprovider.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>

// One child belongs to one task on one Backend. Between turns the child can
// stay alive while Waypoint waits for a decision or a fresh page snapshot.
class OperateSession : public QObject {
    Q_OBJECT
public:
    explicit OperateSession(int idleTimeoutMs = 120000);
    ~OperateSession() override;
    bool busy() const { return active; }
    void submit(const AgentProvider::Invocation &invocation, const QString &directory,
                const QByteArray &key, const QByteArray &schema, const QString &model, const QString &effort,
                bool allowCodexConfig);
    void prewarm(const AgentProvider::Invocation &invocation, const QString &directory,
                 const QByteArray &key, const QByteArray &schema, const QString &model,
                 const QString &effort, bool allowCodexConfig);
    bool matches(const AgentProvider::Invocation &inv, const QByteArray &key) const;
    bool hasHistory() const { return dispatched; }
    void close();

signals:
    void result(const QJsonObject &reply, const QJsonObject &usage, const QString &error);
    void activity(const QJsonObject &event);
    void unsupported(const QByteArray &key, bool pending);

private:
    QProcess *child = nullptr;
    QElapsedTimer turnClock;
    bool reused = false;
    QTimer idle;
    QTimer handshake;
    QByteArray identity, incoming, prompt;
    QString provider, sessionId, turnId, model, effort, answer;
    QJsonObject schema, usage;
    int requestId = 0;
    bool active = false;
    bool ready = false;
    bool dispatched = false;
    void start();
    void sendPrompt();
    void sendRpc(const QString &method, const QJsonObject &params);
    void read();
    void handle(const QJsonObject &event);
    void handleRpc(const QJsonObject &event);
    void handleCodex(const QString &method, const QJsonObject &params);
    void finish(const QJsonObject &reply, const QString &error = {});
    void fail();
};
