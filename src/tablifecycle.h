#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QVariantList>

class TabLifecycle : public QObject {
    Q_OBJECT
    Q_PROPERTY(int idleTimeoutMinutes READ idleTimeoutMinutes WRITE setIdleTimeoutMinutes NOTIFY changed)
    Q_PROPERTY(int suspendedCount READ suspendedCount NOTIFY changed)

public:
    explicit TabLifecycle(QObject *parent = nullptr);

    int idleTimeoutMinutes() const { return m_idleTimeoutMinutes; }
    Q_INVOKABLE void setIdleTimeoutMinutes(int minutes);

    int suspendedCount() const;

    Q_INVOKABLE void touchTab(int tabId, qint64 nowMs = -1);
    Q_INVOKABLE void removeTab(int tabId);
    Q_INVOKABLE QString tabState(int tabId) const;
    Q_INVOKABLE bool isSuspended(int tabId) const;
    Q_INVOKABLE void wakeTab(int tabId, qint64 nowMs = -1);
    Q_INVOKABLE bool suspendTab(int tabId);
    Q_INVOKABLE QVariantList evaluateTabs(const QVariantList &tabs, qint64 nowMs = -1);
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    struct TabRecord {
        qint64 lastActiveMs = 0;
        QString state = QStringLiteral("active");
    };

    static qint64 effectiveNow(qint64 nowMs);

    int m_idleTimeoutMinutes = 30;
    QHash<int, TabRecord> m_tabs;
};
