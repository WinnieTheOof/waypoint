#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class LibraryProjects : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList projects READ projects NOTIFY changed)
    Q_PROPERTY(QString selectedProjectId READ selectedProjectId WRITE selectProject NOTIFY changed)
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)
    Q_PROPERTY(bool privateMode READ privateMode CONSTANT)

public:
    explicit LibraryProjects(const QString &profileDirectory = {}, bool privateMode = false, QObject *parent = nullptr);

    QVariantList projects() const;
    QString selectedProjectId() const { return m_selectedId; }
    QString lastError() const { return m_lastError; }
    bool privateMode() const { return m_privateMode; }

    Q_INVOKABLE void selectProject(const QString &projectId);
    Q_INVOKABLE QVariantMap createProject(const QString &name, const QString &description = {}, const QString &color = {});
    Q_INVOKABLE bool updateProject(const QString &projectId, const QString &name, const QString &description, const QString &color);
    Q_INVOKABLE bool removeProject(const QString &projectId);

    Q_INVOKABLE QVariantMap addLink(const QString &projectId, const QString &title, const QString &url);
    Q_INVOKABLE bool removeLink(const QString &projectId, const QString &url);
    Q_INVOKABLE bool attachChat(const QString &projectId, const QString &chatId, const QString &title);
    Q_INVOKABLE bool detachChat(const QString &projectId, const QString &chatId);
    Q_INVOKABLE bool addNote(const QString &projectId, const QString &note);
    Q_INVOKABLE bool removeNote(const QString &projectId, int index);

    Q_INVOKABLE QVariantList searchProjects(const QString &query) const;
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    struct ProjectRecord {
        QString id;
        QString name;
        QString description;
        QString color;
        QString updatedAt;
        QVariantList links;
        QVariantList chats;
        QStringList notes;
    };

    void loadFromDisk();
    void persist() const;
    int findIndex(const QString &projectId) const;
    static QString sanitizeColor(const QString &raw);
    static QString sanitizeWebUrl(const QString &raw);
    static QVariantMap toVariant(const ProjectRecord &rec);

    QString m_settingsPath;
    bool m_privateMode = false;
    QString m_selectedId;
    QString m_lastError;
    QList<ProjectRecord> m_projects;
};
