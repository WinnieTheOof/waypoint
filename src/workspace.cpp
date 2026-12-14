#include "workspace.h"

#include "backend.h"
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSaveFile>
#include <QUuid>
#include <QUrlQuery>
#include <algorithm>

namespace {
QString statePath() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/workspace.ini";
}

QVariantMap pageEntry(const QUrl &url, const QString &title) {
    return {{"url", url.toString()}, {"title", title.isEmpty() ? url.host() : title.left(200)}};
}
}

Workspace::Workspace(const QString &settingsPath, QObject *parent)
    : QObject(parent), settings(settingsPath.isEmpty() ? statePath() : settingsPath, QSettings::IniFormat) {}

QVariantList Workspace::bookmarks() const { return settings.value("bookmarks").toList(); }
QVariantList Workspace::history() const { return settings.value("history").toList(); }
QVariantList Workspace::workflows() const { return settings.value("workflows").toList(); }
QVariantList Workspace::runs() const { return settings.value("runs").toList(); }
QVariantList Workspace::reports() const { return settings.value("reports").toList(); }
QStringList Workspace::session() const { return settings.value("session").toStringList(); }
QVariantList Workspace::companions() const { return settings.value("companions").toList(); }
QString Workspace::selectedCompanion() const { return settings.value("selectedCompanion").toString(); }
QString Workspace::instructions() const {
    const auto selected = selectedCompanion();
    for (const auto &entry : companions()) {
        const auto companion = entry.toMap();
        if (companion.value("name").toString() == selected)
            return companion.value("instructions").toString();
    }
    return settings.value("instructions").toString();
}
QString Workspace::downloadDirectory() const {
    return QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
}

void Workspace::saveSession(const QStringList &urls) {
    QStringList valid;
    for (const auto &url : urls)
        if (valid.size() < 30 && isWebUrl(QUrl(url)))
            valid.append(url);
    if (valid != session()) {
        settings.setValue("session", valid);
        emit changed();
    }
}

void Workspace::saveInstructions(const QString &text) {
    const auto name = selectedCompanion();
    if (!name.isEmpty()) {
        saveCompanion(name, text);
        return;
    }
    settings.setValue("instructions", text.left(4000));
    emit changed();
}

void Workspace::selectCompanion(const QString &name) {
    if (!name.isEmpty()) {
        const auto entries = companions();
        const auto found = std::find_if(entries.begin(), entries.end(), [&name](const QVariant &entry) {
            return entry.toMap().value("name").toString() == name;
        });
        if (found == entries.end())
            return;
    }
    settings.setValue("selectedCompanion", name);
    emit changed();
}

void Workspace::saveCompanion(const QString &name, const QString &text) {
    const auto key = name.simplified().left(60);
    if (key.isEmpty())
        return;
    auto entries = companions();
    for (qsizetype i = 0; i < entries.size(); ++i)
        if (entries[i].toMap().value("name").toString() == key) {
            entries.removeAt(i);
            break;
        }
    entries.prepend(QVariantMap{{"name", key}, {"instructions", text.left(4000)}});
    if (entries.size() > 25)
        entries.resize(25);
    settings.setValue("companions", entries);
    selectCompanion(key);
}

QUrl Workspace::destination(const QString &text) const {
    const auto value = text.trimmed();
    if (value.isEmpty())
        return {};
    if (value.contains(QRegularExpression(R"(^[A-Za-z][A-Za-z0-9+.-]*://)")) ||
        value.startsWith("localhost") || (!value.contains(' ') && value.contains('.')))
        return Backend::address(value);
    if (value.contains(QRegularExpression(R"(^[A-Za-z][A-Za-z0-9+.-]*:)")))
        return {};
    QUrl search("https://duckduckgo.com/");
    QUrlQuery query;
    query.addQueryItem("q", value);
    search.setQuery(query);
    return search;
}

bool Workspace::sameOrigin(const QUrl &left, const QUrl &right) const {
    if (!isWebUrl(left) || !isWebUrl(right) || left.scheme() != right.scheme() || left.host() != right.host())
        return false;
    const int defaultPort = left.scheme() == "https" ? 443 : 80;
    return left.port(defaultPort) == right.port(defaultPort);
}

QString Workspace::researchScript() const {
    QFile script(":/research-page.js");
    return script.open(QIODevice::ReadOnly) ? QString::fromUtf8(script.readAll()) : QString();
}

bool Workspace::isMeetingPage(const QUrl &url) const {
    if (url.scheme() != "https" || !isWebUrl(url))
        return false;
    const auto host = url.host();
    const auto path = url.path();
    if (host == "meet.google.com")
        return QRegularExpression(R"(^/[a-z]{3}-[a-z]{4}-[a-z]{3}/?$)").match(path).hasMatch();
    if (host == "zoom.us" || host.endsWith(".zoom.us"))
        return QRegularExpression(R"(^/(j|wc/join)/[0-9]+)").match(path).hasMatch();
    if (host == "teams.microsoft.com" || host == "teams.live.com")
        return path.startsWith("/l/meetup-join/") || path.startsWith("/meet/");
    return false;
}

bool Workspace::isWebUrl(const QUrl &url) const {
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
        && (url.scheme() == "https" || url.scheme() == "http");
}

bool Workspace::isBookmarked(const QUrl &url) const {
    for (const auto &entry : bookmarks())
        if (entry.toMap().value("url").toString() == url.toString())
            return true;
    return false;
}

void Workspace::toggleBookmark(const QUrl &url, const QString &title) {
    if (!isWebUrl(url))
        return;
    if (!isBookmarked(url)) {
        remember("bookmarks", pageEntry(url, title), 200);
        return;
    }
    auto entries = bookmarks();
    for (qsizetype i = 0; i < entries.size(); ++i)
        if (entries[i].toMap().value("url").toString() == url.toString()) {
            entries.removeAt(i);
            break;
        }
    settings.setValue("bookmarks", entries);
    emit changed();
}

void Workspace::visit(const QUrl &url, const QString &title) {
    if (isWebUrl(url))
        remember("history", pageEntry(url, title), 200);
}

void Workspace::saveWorkflow(const QString &title, const QString &goal, const QString &mode) {
    if (goal.trimmed().isEmpty() || !QStringList{"operate", "ask", "research", "delegate"}.contains(mode))
        return;
    auto entries = workflows();
    const auto name = title.trimmed().left(160);
    for (qsizetype i = 0; i < entries.size(); ++i)
        if (entries[i].toMap().value("title").toString() == name) {
            entries.removeAt(i);
            break;
        }
    entries.prepend(QVariantMap{{"title", name}, {"goal", goal.left(4000)}, {"mode", mode}});
    if (entries.size() > 40)
        entries.resize(40);
    settings.setValue("workflows", entries);
    emit changed();
}

void Workspace::recordRun(const QString &goal, const QString &mode, const QString &state, const QString &result) {
    if (goal.trimmed().isEmpty())
        return;
    remember("runs", {
        {"title", goal.simplified().left(160)},
        {"goal", goal.left(4000)},
        {"mode", mode},
        {"state", state},
        {"body", result.left(32000)},
        {"date", QDateTime::currentDateTime().toString(Qt::ISODate)}
    }, 60);
}

void Workspace::saveReport(const QString &title, const QString &body) {
    if (body.trimmed().isEmpty())
        return;
    remember("reports", {{"title", title.left(200)}, {"body", body.left(64000)},
                         {"date", QDateTime::currentDateTime().toString(Qt::ISODate)}}, 30);
}

void Workspace::saveMeetingReport(const QString &meetingId, const QString &title, const QString &body) {
    if (meetingId.isEmpty() || body.trimmed().isEmpty())
        return;
    removeMeetingReport(meetingId);
    remember("reports", {{"title", title.left(200)}, {"body", body.left(64000)},
                         {"date", QDateTime::currentDateTime().toString(Qt::ISODate)},
                         {"meetingId", meetingId}}, 30);
}

void Workspace::removeMeetingReport(const QString &meetingId) {
    if (meetingId.isEmpty())
        return;
    auto entries = reports();
    const auto oldSize = entries.size();
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&meetingId](const QVariant &entry) {
        return entry.toMap().value("meetingId").toString() == meetingId;
    }), entries.end());
    if (entries.size() != oldSize) {
        settings.setValue("reports", entries);
        emit changed();
    }
}

QString Workspace::pageScript(const QVariantMap &action, const QString &snapshot) const {
    QFile script(":/page-agent.js");
    if (!script.open(QIODevice::ReadOnly))
        return {};
    QJsonArray arguments{action.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(QJsonObject::fromVariantMap(action)), snapshot};
    return QStringLiteral("(() => { %1; return pageAgentStep(...%2); })()")
        .arg(QString::fromUtf8(script.readAll()), QString::fromUtf8(QJsonDocument(arguments).toJson(QJsonDocument::Compact)));
}

QString Workspace::exportReport(const QString &title, const QString &body) const {
    const auto directory = downloadDirectory();
    if (directory.isEmpty() || body.trimmed().isEmpty() || !QDir().mkpath(directory))
        return {};
    const auto fileName = "waypoint-" + QDateTime::currentDateTime().toString("yyyyMMdd")
        + "-" + QUuid::createUuid().toString(QUuid::Id128).left(12) + ".md";
    const auto path = QDir(directory).filePath(fileName);
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const auto markdown = ("# " + title.simplified().left(200) + "\n\n" + body + "\n").toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(markdown) != markdown.size() || !file.commit())
        return {};
    return path;
}

void Workspace::copy(const QString &text) const {
    QGuiApplication::clipboard()->setText(text);
}

void Workspace::remember(const QString &key, const QVariantMap &entry, int maximum) {
    auto entries = settings.value(key).toList();
    const auto url = entry.value("url");
    if (url.isValid())
        for (qsizetype i = 0; i < entries.size(); ++i)
            if (entries[i].toMap().value("url") == url) {
                entries.removeAt(i);
                break;
            }
    entries.prepend(entry);
    if (entries.size() > maximum)
        entries.resize(maximum);
    settings.setValue(key, entries);
    emit changed();
}
