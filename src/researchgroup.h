#pragma once

#include "backend.h"
#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QVariantMap>

class ResearchGroup : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(int completedCount READ completedCount NOTIFY changed)
public:
    explicit ResearchGroup(QObject *parent = nullptr);
    bool busy() const { return running || primary.busy() || independent.busy(); }
    int completedCount() const { return int(primaryDone) + int(independentDone); }

    Q_INVOKABLE void start(const QString &question, const QString &previousTurns = {},
                           const QString &instructions = {}, const QString &chatId = {},
                           const QVariantMap &modelOptions = {});
    Q_INVOKABLE void stop();

signals:
    void changed();
    void ready(const QJsonArray &reports);
    void failed(const QString &message);
    void tokenUsage(const QString &category, const QString &chatId, const QVariantMap &usage);

private:
    Backend primary;
    Backend independent;
    bool running = false;
    bool primaryDone = false;
    bool independentDone = false;
    void finishIfReady();
};
