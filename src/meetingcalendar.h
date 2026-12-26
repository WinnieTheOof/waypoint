#pragma once

#include <QDateTime>
#include <QFutureWatcher>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

// One explicitly linked, read-only local iCalendar file per regular profile.
class MeetingCalendar : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(bool previewing READ previewing NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString fileName READ fileName NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int skipped READ skipped NOTIFY changed)
    Q_PROPERTY(QVariantList events READ events NOTIFY changed)
    Q_PROPERTY(QVariantMap reminder READ reminder NOTIFY changed)

public:
    MeetingCalendar(const QString &settingsPath, bool enabled, QObject *parent = nullptr);
    bool connected() const { return !path.isEmpty(); }
    bool previewing() const { return !candidate.isEmpty(); }
    bool busy() const { return loading; }
    QString fileName() const;
    QString error() const { return failure; }
    int skipped() const { return omitted; }
    QVariantList events() const { return schedule; }
    QVariantMap reminder() const;

    Q_INVOKABLE void preview(const QUrl &file);
    Q_INVOKABLE bool confirm();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void dismiss(const QString &id);
    Q_INVOKABLE void reset();

    static QVariantMap read(const QString &path, const QDateTime &now);

signals:
    void changed();
    void approaching(const QString &id, const QString &title);

private:
    QSettings settings;
    bool enabled;
    QString path, candidate, failure;
    QVariantList schedule;
    int omitted = 0;
    bool loading = false;
    QTimer timer;
    QFutureWatcher<QVariantMap> reader;
    void publish();
};
