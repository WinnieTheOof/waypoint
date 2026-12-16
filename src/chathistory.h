#pragma once

#include <QObject>
#include <QSettings>
#include <QVariantList>
#include <QVariantMap>

class ChatHistory : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString selected READ selected NOTIFY changed)
public:
    ChatHistory(const QString &path, bool enabled, QObject *parent = nullptr);

    QString selected() const;
    Q_INVOKABLE QVariantMap chat(const QString &id) const;
    Q_INVOKABLE QVariantList search(const QString &query, bool archived, bool transcriptsOnly = false) const;
    Q_INVOKABLE bool select(const QString &id);
    Q_INVOKABLE QString createChat();
    Q_INVOKABLE QString saveDraft(const QString &id, const QString &draft);
    Q_INVOKABLE QString saveQueue(const QString &id, const QVariantList &queue, const QString &draft);
    Q_INVOKABLE QString appendExchange(const QString &id, const QString &question, const QString &answer,
                                       const QString &draft = {}, const QVariantMap &table = {});
    Q_INVOKABLE bool rename(const QString &id, const QString &title);
    Q_INVOKABLE bool setArchived(const QString &id, bool archived);
    Q_INVOKABLE bool setPinned(const QString &id, bool pinned);
    Q_INVOKABLE bool remove(const QString &id);

signals:
    void changed();

private:
    QSettings settings;
    const bool enabled;
    QVariantMap editableChat(const QString &id, const QString &firstText) const;
    bool save(const QVariantMap &entry);
    bool sync();
};
