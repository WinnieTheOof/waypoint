#pragma once

#include <QObject>
#include <QSettings>
#include <QUrl>
#include <QVariantList>

class Workspace : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList bookmarks READ bookmarks NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    Q_PROPERTY(QVariantList workflows READ workflows NOTIFY changed)
    Q_PROPERTY(QVariantList reports READ reports NOTIFY changed)
    Q_PROPERTY(QStringList session READ session WRITE saveSession NOTIFY changed)
    Q_PROPERTY(QString instructions READ instructions WRITE saveInstructions NOTIFY changed)
    Q_PROPERTY(QString downloadDirectory READ downloadDirectory CONSTANT)
public:
    explicit Workspace(const QString &settingsPath = {}, QObject *parent = nullptr);

    QVariantList bookmarks() const;
    QVariantList history() const;
    QVariantList reports() const;
    QVariantList workflows() const;
    QStringList session() const;
    QString instructions() const;
    QString downloadDirectory() const;
    void saveSession(const QStringList &urls);
    void saveInstructions(const QString &text);

    Q_INVOKABLE QUrl destination(const QString &text) const;
    Q_INVOKABLE bool isWebUrl(const QUrl &url) const;
    Q_INVOKABLE bool isBookmarked(const QUrl &url) const;
    Q_INVOKABLE void toggleBookmark(const QUrl &url, const QString &title);
    Q_INVOKABLE void visit(const QUrl &url, const QString &title);
    Q_INVOKABLE void saveWorkflow(const QString &title, const QString &goal, const QString &mode);
    Q_INVOKABLE void saveReport(const QString &title, const QString &body);
    Q_INVOKABLE QString pageScript(const QVariantMap &action = {}, const QString &snapshot = {}) const;
    Q_INVOKABLE QString exportReport(const QString &title, const QString &body) const;
    Q_INVOKABLE void copy(const QString &text) const;
signals:
    void changed();
private:
    QSettings settings;
    void remember(const QString &key, const QVariantMap &entry, int maximum);
};
