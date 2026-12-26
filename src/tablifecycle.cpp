#include "tablifecycle.h"

#include <QDateTime>
#include <QVariantMap>
#include <algorithm>

TabLifecycle::TabLifecycle(QObject *parent)
    : QObject(parent) {}

qint64 TabLifecycle::effectiveNow(qint64 nowMs) {
    return nowMs >= 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
}

void TabLifecycle::setIdleTimeoutMinutes(int minutes) {
    const int clamped = std::clamp(minutes, 0, 1440);
    if (m_idleTimeoutMinutes == clamped)
        return;
    m_idleTimeoutMinutes = clamped;
    if (clamped == 0) {
        for (auto &tab : m_tabs)
            tab.state = QStringLiteral("active");
    }
    emit changed();
}

int TabLifecycle::suspendedCount() const {
    int count = 0;
    for (auto it = m_tabs.constBegin(); it != m_tabs.constEnd(); ++it) {
        if (it.value().state != QStringLiteral("active"))
            ++count;
    }
    return count;
}

void TabLifecycle::touchTab(int tabId, qint64 nowMs) {
    if (tabId < 0)
        return;
    const qint64 ts = effectiveNow(nowMs);
    auto it = m_tabs.find(tabId);
    if (it == m_tabs.end()) {
        m_tabs.insert(tabId, TabRecord{ts, QStringLiteral("active")});
        return;
    }
    const bool stateChanged = it.value().state != QStringLiteral("active");
    it.value().lastActiveMs = ts;
    it.value().state = QStringLiteral("active");
    if (stateChanged)
        emit changed();
}

void TabLifecycle::removeTab(int tabId) {
    auto it = m_tabs.find(tabId);
    if (it == m_tabs.end())
        return;
    const bool wasSuspended = it.value().state != QStringLiteral("active");
    m_tabs.erase(it);
    if (wasSuspended)
        emit changed();
}

QString TabLifecycle::tabState(int tabId) const {
    const auto it = m_tabs.constFind(tabId);
    if (it == m_tabs.constEnd())
        return QStringLiteral("active");
    return it.value().state;
}

bool TabLifecycle::isSuspended(int tabId) const {
    return tabState(tabId) != QStringLiteral("active");
}

void TabLifecycle::wakeTab(int tabId, qint64 nowMs) {
    touchTab(tabId, nowMs);
}

bool TabLifecycle::suspendTab(int tabId) {
    if (tabId < 0)
        return false;
    auto it = m_tabs.find(tabId);
    if (it == m_tabs.end()) {
        m_tabs.insert(tabId, TabRecord{effectiveNow(-1), QStringLiteral("frozen")});
        emit changed();
        return true;
    }
    if (it.value().state == QStringLiteral("frozen"))
        return false;
    it.value().state = QStringLiteral("frozen");
    emit changed();
    return true;
}

QVariantList TabLifecycle::evaluateTabs(const QVariantList &tabs, qint64 nowMs) {
    QVariantList newlySuspended;
    if (m_idleTimeoutMinutes <= 0)
        return newlySuspended;

    const qint64 now = effectiveNow(nowMs);
    const qint64 thresholdMs = static_cast<qint64>(m_idleTimeoutMinutes) * 60LL * 1000LL;
    bool dirty = false;

    for (const QVariant &entry : tabs) {
        const QVariantMap map = entry.toMap();
        const int tabId = map.value(QStringLiteral("tabId"), -1).toInt();
        if (tabId < 0)
            continue;

        const bool active = map.value(QStringLiteral("active")).toBool();
        const bool split = map.value(QStringLiteral("split")).toBool();
        const bool pinned = map.value(QStringLiteral("pinned")).toBool();
        const bool audible = map.value(QStringLiteral("audible")).toBool();
        const bool capturingMedia = map.value(QStringLiteral("capturingMedia")).toBool();
        const bool worker = map.value(QStringLiteral("worker")).toBool();
        const bool initialized = map.value(QStringLiteral("initialized"), true).toBool();

        auto it = m_tabs.find(tabId);
        if (it == m_tabs.end())
            it = m_tabs.insert(tabId, TabRecord{now, QStringLiteral("active")});

        if (active || split || pinned || audible || capturingMedia || worker || !initialized) {
            if (active || split || audible || capturingMedia)
                it.value().lastActiveMs = now;
            if (it.value().state != QStringLiteral("active")) {
                it.value().state = QStringLiteral("active");
                dirty = true;
            }
            continue;
        }

        if (it.value().state == QStringLiteral("active")
                && (now - it.value().lastActiveMs) >= thresholdMs) {
            it.value().state = QStringLiteral("frozen");
            newlySuspended.append(tabId);
            dirty = true;
        }
    }

    if (dirty)
        emit changed();
    return newlySuspended;
}

void TabLifecycle::reset() {
    const bool hadChanges = !m_tabs.isEmpty() || m_idleTimeoutMinutes != 30;
    m_tabs.clear();
    m_idleTimeoutMinutes = 30;
    if (hadChanges)
        emit changed();
}
