#pragma once

#include "researchgroup.h"
#include <QSettings>
#include <QDateTime>
#include <QTimer>

class Workspace;

class RoutineScheduler : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList routines READ routines NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
public:
    explicit RoutineScheduler(Workspace &workspace, const QString &path, bool enabled, QObject *parent = nullptr);

    QVariantList routines() const { return entries; }
    bool running() const { return !currentId.isEmpty() || research.busy() || synthesis.busy(); }
    QString notice() const { return statusMessage; }

    Q_INVOKABLE bool add(const QString &name, const QString &question, const QDateTime &first, int intervalMinutes);
    Q_INVOKABLE void toggle(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void runNow(const QString &id);
    Q_INVOKABLE void stop();

signals:
    void changed();

private:
    Workspace &workspace;
    QSettings settings;
    QTimer timer;
    ResearchGroup research;
    Backend synthesis;
    QVariantList entries;
    QString currentId;
    QString statusMessage;
    bool enabled;
    bool writingFailed = false;

    qsizetype indexOf(const QString &id) const;
    bool persist();
    void arm();
    void runDue();
    void start(qsizetype index, bool scheduled);
    void finish(const QString &state, const QString &answer);
};
