#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class ChatHistory : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString selected READ selected NOTIFY changed)
    Q_PROPERTY(int unreadCount READ unreadCount NOTIFY changed)
public:
    ChatHistory(const QString &path, bool enabled, QObject *parent = nullptr);

    QString selected() const;
    int unreadCount() const;
    Q_INVOKABLE QVariantMap chat(const QString &id) const;
    Q_INVOKABLE QVariantMap activeChat() const;
    Q_INVOKABLE QVariantList search(const QString &query, bool archived, bool transcriptsOnly = false) const;
    Q_INVOKABLE QVariantList searchFiltered(const QString &query, bool archived = false, bool transcriptsOnly = false,
                                            const QString &companionFilter = {}, bool unreadOnly = false,
                                            bool routinesOnly = false) const;
    Q_INVOKABLE bool select(const QString &id);
    Q_INVOKABLE QString createChat();
    Q_INVOKABLE QString saveDraft(const QString &id, const QString &draft);
    Q_INVOKABLE bool saveReadingPosition(const QString &id, bool expanded, double fraction, int turnCount);
    Q_INVOKABLE QString saveQueue(const QString &id, const QVariantList &queue, const QString &draft);
    Q_INVOKABLE QString appendExchange(const QString &id, const QString &question, const QString &answer,
                                       const QString &draft = {}, const QVariantMap &table = {});
    Q_INVOKABLE bool updateTurnTable(const QString &id, int turnIndex, const QVariantMap &table);
    Q_INVOKABLE bool rename(const QString &id, const QString &title);
    Q_INVOKABLE bool setArchived(const QString &id, bool archived);
    Q_INVOKABLE bool setPinned(const QString &id, bool pinned);
    Q_INVOKABLE bool setCompanion(const QString &id, const QString &companion);
    Q_INVOKABLE bool setProvider(const QString &id, const QString &provider);
    Q_INVOKABLE bool setUnread(const QString &id, bool unread);
    Q_INVOKABLE bool markRoutine(const QString &id, const QString &routineId = {});
    Q_INVOKABLE QStringList companions() const;
    Q_INVOKABLE bool remove(const QString &id);
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    QSettings settings;
    const bool enabled;
    QVariantMap editableChat(const QString &id, const QString &firstText) const;
    bool save(const QVariantMap &entry);
    bool sync();
};
