#include "libraryprojects.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>

namespace {
constexpr int kMaxProjects = 40;
constexpr int kMaxLinksPerProject = 60;
constexpr int kMaxNotesPerProject = 40;
}

LibraryProjects::LibraryProjects(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent), m_privateMode(privateMode) {
    if (!profileDirectory.trimmed().isEmpty()) {
        m_settingsPath = QDir(profileDirectory.trimmed()).filePath(QStringLiteral("projects.ini"));
    } else if (!m_privateMode) {
        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (!appData.isEmpty())
            m_settingsPath = QDir(appData).filePath(QStringLiteral("projects.ini"));
    }
    loadFromDisk();
}

QString LibraryProjects::sanitizeColor(const QString &raw) {
    static const QRegularExpression hexRe(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    const QString trimmed = raw.trimmed();
    return hexRe.match(trimmed).hasMatch() ? trimmed.toLower() : QStringLiteral("#2563eb");
}

QString LibraryProjects::sanitizeWebUrl(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 2048)
        return {};
    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty())
        return {};
    if (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http"))
        return {};
    return url.toString(QUrl::FullyEncoded);
}

QVariantMap LibraryProjects::toVariant(const ProjectRecord &rec) {
    return {
        {QStringLiteral("id"), rec.id},
        {QStringLiteral("name"), rec.name},
        {QStringLiteral("description"), rec.description},
        {QStringLiteral("color"), rec.color},
        {QStringLiteral("updatedAt"), rec.updatedAt},
        {QStringLiteral("links"), rec.links},
        {QStringLiteral("chats"), rec.chats},
        {QStringLiteral("notes"), rec.notes},
        {QStringLiteral("itemCount"), rec.links.size() + rec.chats.size() + rec.notes.size()}
    };
}

void LibraryProjects::loadFromDisk() {
    m_projects.clear();
    m_selectedId.clear();
    if (m_privateMode || m_settingsPath.isEmpty() || !QFileInfo::exists(m_settingsPath))
        return;

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const int count = settings.beginReadArray(QStringLiteral("projects"));
    for (int i = 0; i < count && m_projects.size() < kMaxProjects; ++i) {
        settings.setArrayIndex(i);
        ProjectRecord rec;
        rec.id = settings.value(QStringLiteral("id")).toString().trimmed();
        rec.name = settings.value(QStringLiteral("name")).toString().simplified().left(80);
        if (rec.id.isEmpty() || rec.name.isEmpty())
            continue;
        rec.description = settings.value(QStringLiteral("description")).toString().trimmed().left(400);
        rec.color = sanitizeColor(settings.value(QStringLiteral("color")).toString());
        rec.updatedAt = settings.value(QStringLiteral("updatedAt")).toString();
        rec.links = settings.value(QStringLiteral("links")).toList();
        rec.chats = settings.value(QStringLiteral("chats")).toList();
        rec.notes = settings.value(QStringLiteral("notes")).toStringList();
        m_projects.append(rec);
    }
    settings.endArray();
    if (!m_projects.isEmpty())
        m_selectedId = m_projects.first().id;
}

void LibraryProjects::persist() const {
    if (m_privateMode || m_settingsPath.isEmpty())
        return;
    const QFileInfo info(m_settingsPath);
    QDir().mkpath(info.absolutePath());

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    settings.remove(QStringLiteral("projects"));
    settings.beginWriteArray(QStringLiteral("projects"), static_cast<int>(m_projects.size()));
    for (int i = 0; i < m_projects.size(); ++i) {
        settings.setArrayIndex(i);
        const ProjectRecord &rec = m_projects.at(i);
        settings.setValue(QStringLiteral("id"), rec.id);
        settings.setValue(QStringLiteral("name"), rec.name);
        settings.setValue(QStringLiteral("description"), rec.description);
        settings.setValue(QStringLiteral("color"), rec.color);
        settings.setValue(QStringLiteral("updatedAt"), rec.updatedAt);
        settings.setValue(QStringLiteral("links"), rec.links);
        settings.setValue(QStringLiteral("chats"), rec.chats);
        settings.setValue(QStringLiteral("notes"), rec.notes);
    }
    settings.endArray();
    settings.sync();
}

int LibraryProjects::findIndex(const QString &projectId) const {
    for (int i = 0; i < m_projects.size(); ++i) {
        if (m_projects.at(i).id == projectId)
            return i;
    }
    return -1;
}

QVariantList LibraryProjects::projects() const {
    QVariantList out;
    for (const ProjectRecord &rec : m_projects)
        out.append(toVariant(rec));
    return out;
}

void LibraryProjects::selectProject(const QString &projectId) {
    const QString trimmed = projectId.trimmed();
    if (trimmed == m_selectedId)
        return;
    if (!trimmed.isEmpty() && findIndex(trimmed) < 0)
        return;
    m_selectedId = trimmed;
    emit changed();
}

QVariantMap LibraryProjects::createProject(const QString &name, const QString &description, const QString &color) {
    const QString cleanName = name.simplified().left(80);
    if (cleanName.isEmpty())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Enter a project name.")}};
    if (m_projects.size() >= kMaxProjects)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Maximum number of projects reached.")}};

    ProjectRecord rec;
    rec.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    rec.name = cleanName;
    rec.description = description.trimmed().left(400);
    rec.color = sanitizeColor(color);
    rec.updatedAt = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);
    m_projects.prepend(rec);
    m_selectedId = rec.id;
    persist();
    emit changed();
    return {{QStringLiteral("ok"), true}, {QStringLiteral("id"), rec.id}};
}

bool LibraryProjects::updateProject(const QString &projectId, const QString &name, const QString &description, const QString &color) {
    const int idx = findIndex(projectId);
    const QString cleanName = name.simplified().left(80);
    if (idx < 0 || cleanName.isEmpty())
        return false;
    m_projects[idx].name = cleanName;
    m_projects[idx].description = description.trimmed().left(400);
    m_projects[idx].color = sanitizeColor(color);
    m_projects[idx].updatedAt = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);
    persist();
    emit changed();
    return true;
}

bool LibraryProjects::removeProject(const QString &projectId) {
    const int idx = findIndex(projectId);
    if (idx < 0)
        return false;
    m_projects.removeAt(idx);
    if (m_selectedId == projectId)
        m_selectedId = m_projects.isEmpty() ? QString() : m_projects.first().id;
    persist();
    emit changed();
    return true;
}

QVariantMap LibraryProjects::addLink(const QString &projectId, const QString &title, const QString &url) {
    const int idx = findIndex(projectId);
    if (idx < 0)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Project not found.")}};
    const QString cleanUrl = sanitizeWebUrl(url);
    if (cleanUrl.isEmpty())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Enter a valid http:// or https:// URL.")}};

    QString cleanTitle = title.simplified().left(160);
    if (cleanTitle.isEmpty())
        cleanTitle = cleanUrl;

    auto &links = m_projects[idx].links;
    for (int i = 0; i < links.size(); ++i) {
        if (links.at(i).toMap().value(QStringLiteral("url")).toString() == cleanUrl) {
            links[i] = QVariantMap{{QStringLiteral("title"), cleanTitle}, {QStringLiteral("url"), cleanUrl}};
            m_projects[idx].updatedAt = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);
            persist();
            emit changed();
            return {{QStringLiteral("ok"), true}, {QStringLiteral("updated"), true}};
        }
    }
    if (links.size() >= kMaxLinksPerProject) {
        m_lastError = tr("Maximum number of links (%1) reached for this project. Remove a link before adding another.")
                          .arg(kMaxLinksPerProject);
        emit changed();
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), m_lastError}};
    }
    m_lastError.clear();
    links.prepend(QVariantMap{{QStringLiteral("title"), cleanTitle}, {QStringLiteral("url"), cleanUrl}});
    m_projects[idx].updatedAt = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);
    persist();
    emit changed();
    return {{QStringLiteral("ok"), true}, {QStringLiteral("updated"), false}};
}

bool LibraryProjects::removeLink(const QString &projectId, const QString &url) {
    const int idx = findIndex(projectId);
    if (idx < 0)
        return false;
    auto &links = m_projects[idx].links;
    const auto removed = links.removeIf([&url](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("url")).toString() == url;
    });
    if (!removed)
        return false;
    m_projects[idx].updatedAt = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);
    persist();
    emit changed();
    return true;
}

bool LibraryProjects::attachChat(const QString &projectId, const QString &chatId, const QString &title) {
    const int idx = findIndex(projectId);
    const QString cid = chatId.trimmed();
    if (idx < 0 || cid.isEmpty())
        return false;
    auto &chats = m_projects[idx].chats;
    const QString cleanTitle = title.simplified().isEmpty() ? tr("Saved chat") : title.simplified().left(120);
    for (int i = 0; i < chats.size(); ++i) {
        if (chats.at(i).toMap().value(QStringLiteral("chatId")).toString() == cid) {
            chats[i] = QVariantMap{{QStringLiteral("chatId"), cid}, {QStringLiteral("title"), cleanTitle}};
            persist();
            emit changed();
            return true;
        }
    }
    chats.prepend(QVariantMap{{QStringLiteral("chatId"), cid}, {QStringLiteral("title"), cleanTitle}});
    m_projects[idx].updatedAt = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);
    persist();
    emit changed();
    return true;
}

bool LibraryProjects::detachChat(const QString &projectId, const QString &chatId) {
    const int idx = findIndex(projectId);
    if (idx < 0)
        return false;
    const auto removed = m_projects[idx].chats.removeIf([&chatId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("chatId")).toString() == chatId;
    });
    if (!removed)
        return false;
    persist();
    emit changed();
    return true;
}

bool LibraryProjects::addNote(const QString &projectId, const QString &note) {
    const int idx = findIndex(projectId);
    const QString clean = note.trimmed().left(800);
    if (idx < 0 || clean.isEmpty())
        return false;
    auto &notes = m_projects[idx].notes;
    if (notes.size() >= kMaxNotesPerProject) {
        m_lastError = tr("Maximum number of notes (%1) reached for this project. Remove a note before adding another.")
                          .arg(kMaxNotesPerProject);
        emit changed();
        return false;
    }
    m_lastError.clear();
    notes.prepend(clean);
    m_projects[idx].updatedAt = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);
    persist();
    emit changed();
    return true;
}

bool LibraryProjects::removeNote(const QString &projectId, int index) {
    const int idx = findIndex(projectId);
    if (idx < 0 || index < 0 || index >= m_projects[idx].notes.size())
        return false;
    m_projects[idx].notes.removeAt(index);
    m_projects[idx].updatedAt = QDateTime::currentDateTimeUtc().toUTC().toString(Qt::ISODate);
    persist();
    emit changed();
    return true;
}

QVariantList LibraryProjects::searchProjects(const QString &query) const {
    const QString q = query.trimmed().toLower();
    if (q.isEmpty())
        return projects();
    QVariantList matches;
    for (const ProjectRecord &rec : m_projects) {
        bool hit = rec.name.toLower().contains(q) || rec.description.toLower().contains(q);
        if (!hit) {
            for (const QString &n : rec.notes) {
                if (n.toLower().contains(q)) {
                    hit = true;
                    break;
                }
            }
        }
        if (!hit) {
            for (const QVariant &entry : rec.links) {
                const QVariantMap link = entry.toMap();
                if (link.value(QStringLiteral("title")).toString().toLower().contains(q)
                        || link.value(QStringLiteral("url")).toString().toLower().contains(q)) {
                    hit = true;
                    break;
                }
            }
        }
        if (hit)
            matches.append(toVariant(rec));
    }
    return matches;
}

void LibraryProjects::reset() {
    m_projects.clear();
    m_selectedId.clear();
    m_lastError.clear();
    if (!m_privateMode && !m_settingsPath.isEmpty())
        QFile::remove(m_settingsPath);
    emit changed();
}
