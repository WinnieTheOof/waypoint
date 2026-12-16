#pragma once

#include <QHash>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <memory>

class TaskScratchpad : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)

public:
    explicit TaskScratchpad(const QString &profileDirectory = {}, bool privateMode = false,
                            QObject *parent = nullptr);

    bool privateMode() const { return m_privateMode; }

    Q_INVOKABLE QVariantMap addOrUpdateItem(const QString &chatId, const QVariantMap &item);
    Q_INVOKABLE QVariantMap addItemFromJson(const QString &chatId, const QString &jsonText);
    Q_INVOKABLE QVariantList itemsForChat(const QString &chatId) const;
    Q_INVOKABLE int itemCount(const QString &chatId) const;
    Q_INVOKABLE int eventCount(const QString &chatId) const;
    Q_INVOKABLE bool removeItem(const QString &chatId, const QString &itemId);
    Q_INVOKABLE void clearChat(const QString &chatId);
    Q_INVOKABLE QVariantList contextPayload(const QString &chatId) const;
    Q_INVOKABLE QVariantMap toResultTable(const QString &chatId, const QString &title = {}) const;
    Q_INVOKABLE QString buildIcs(const QString &chatId, const QString &calendarName = {}) const;
    Q_INVOKABLE QVariantMap exportIcs(const QString &chatId, const QString &destinationPathOrDir,
                                      const QString &calendarName = {}) const;
    Q_INVOKABLE QUrl googleCalendarEventUrl(const QVariantMap &item) const;
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    static QString normalizeChatKey(const QString &chatId);
    static QString normalizeCategory(const QString &category, const QVariantMap &fields);
    static QString sanitizeWebUrl(const QString &raw);
    static QVariantMap sanitizeFields(const QVariantMap &rawFields);
    static QString escapeIcsText(const QString &text);
    static bool parseIsoDate(const QString &dateStr, int *year, int *month, int *day);
    static bool parseTimeHm(const QString &timeStr, int *hour, int *minute);

    QVariantList loadItems(const QString &key) const;
    void saveItems(const QString &key, const QVariantList &items);

    bool m_privateMode = false;
    std::unique_ptr<QSettings> m_settings;
    QHash<QString, QVariantList> m_memoryItems;
};
