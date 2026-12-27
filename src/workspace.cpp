#include "workspace.h"

#include "agentprovider.h"
#include "backend.h"
#include "browsersettings.h"
#include "documentattachments.h"
#include "reportexport.h"
#include "resulttable.h"
#include <QClipboard>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QColor>
#include <QHash>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaEnum>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUuid>
#include <QUrlQuery>
#include <QWebEnginePermission>
#include <algorithm>

namespace {
QString statePath() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/workspace.ini";
}

QVariantMap pageEntry(const QUrl &url, const QString &title) {
    return {{"url", url.toString()}, {"title", title.isEmpty() ? url.host() : title.left(200)}};
}

QUrl permissionOrigin(const QUrl &url) {
    auto origin = url.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment);
    if (origin.port() == (origin.scheme() == "https" ? 443 : 80))
        origin.setPort(-1);
    return origin;
}

const QStringList usageCategories{"chat", "browser", "delegated", "research", "routine", "meeting"};
const QStringList usageCounters{"input", "cached", "output", "calls"};

void addUsage(QVariantMap &total, const QVariantMap &usage) {
    for (const auto &key : usageCounters)
        total[key] = total.value(key).toLongLong() + usage.value(key).toLongLong();
}
}

Workspace::Workspace(const QString &settingsPath, QObject *parent)
    : QObject(parent), settings(settingsPath.isEmpty() ? statePath() : settingsPath, QSettings::IniFormat) {}

QVariantList Workspace::bookmarks() const { return m_privateMode ? QVariantList{} : settings.value("bookmarks").toList(); }
QVariantList Workspace::history() const { return m_privateMode ? QVariantList{} : settings.value("history").toList(); }
QVariantList Workspace::workflows() const {
    auto skills = settings.value("workflows").toList();
    for (auto &value : skills) {
        auto skill = value.toMap();
        if (skill.value("id").toString().isEmpty()) {
            const auto title = skill.value("title").toString();
            skill["id"] = "legacy-" + QString::fromLatin1(QCryptographicHash::hash(title.toUtf8(), QCryptographicHash::Sha256).toHex());
        }
        if (!skill.contains("scope"))
            skill["scope"] = QString();
        value = skill;
    }
    return skills;
}

QVariantMap Workspace::memories() const {
    return settings.value("memories").toMap();
}

QString Workspace::memory(const QString &companion) const {
    const auto stored = memories();
    if (companion.isEmpty())
        return stored.value("profile").toString();
    return stored.value("companions").toMap().value(companion).toString();
}

QString Workspace::memoryContext(const QString &companion) const {
    QStringList sections;
    const auto profile = memory();
    if (!profile.isEmpty())
        sections.append("Profile memory\n" + profile);
    const auto personal = companion.isEmpty() ? QString() : memory(companion);
    if (!personal.isEmpty())
        sections.append("Companion memory\n" + personal);
    return sections.join("\n\n");
}

bool Workspace::saveMemory(const QString &companion, const QString &text) {
    if (!companion.isEmpty() && !hasCompanion(companion))
        return false;
    auto stored = memories();
    const auto content = text.trimmed().left(4000);
    if (companion.isEmpty()) {
        stored["profile"] = content;
    } else {
        auto named = stored.value("companions").toMap();
        if (content.isEmpty())
            named.remove(companion);
        else
            named[companion] = content;
        stored["companions"] = named;
    }
    settings.setValue("memories", stored);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;
    emit memoryChanged();
    return true;
}
QVariantList Workspace::runs() const { return m_privateMode ? QVariantList{} : settings.value("runs").toList(); }
QVariantList Workspace::savedDelegations() const { return m_privateMode ? QVariantList{} : settings.value("savedDelegations").toList(); }
QVariantList Workspace::reports() const { return m_privateMode ? QVariantList{} : settings.value("reports").toList(); }
QStringList Workspace::session() const {
    return m_privateMode ? QStringList{} : settings.value("session").toStringList();
}
QVariantList Workspace::sessionTabs() const {
    if (m_privateMode)
        return {};
    if (settings.contains("sessionTabs"))
        return normalizedSessionTabs(settings.value("sessionTabs").toList());
    QVariantList tabs;
    for (const auto &url : session())
        tabs.append(QVariantMap{{"url", url}});
    return normalizedSessionTabs(tabs);
}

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
    return settings.value("downloadDirectory", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).toString();
}

QUrl Workspace::downloadFolder() const {
    return QUrl::fromLocalFile(downloadDirectory());
}

bool Workspace::askDownloadLocation() const {
    return settings.value("askDownloadLocation", true).toBool();
}

void Workspace::setAskDownloadLocation(bool ask) {
    if (ask == askDownloadLocation())
        return;
    settings.setValue("askDownloadLocation", ask);
    emit downloadPreferencesChanged();
}

bool Workspace::setDownloadFolder(const QUrl &folder) {
    if (folder.isEmpty()) {
        settings.remove("downloadDirectory");
    } else {
        const QFileInfo target(folder.toLocalFile());
        const auto directory = target.canonicalFilePath();
        if (!folder.isLocalFile() || !folder.host().isEmpty() || !target.isAbsolute() || !target.isDir() || directory.isEmpty())
            return false;
        settings.setValue("downloadDirectory", directory);
    }
    emit downloadPreferencesChanged();
    return true;
}

QUrl Workspace::suggestedDownloadFile(const QString &name, const QStringList &reserved) const {
    const auto location = downloadDirectory();
    const auto filename = QFileInfo(name).fileName();
    if (location.isEmpty() || filename.isEmpty() || filename == "." || filename == ".."
            || !QDir().mkpath(location))
        return {};
    const auto directory = QFileInfo(location).canonicalFilePath();
    if (directory.isEmpty())
        return {};
    const QDir folder(directory);
    const auto extension = filename.lastIndexOf('.');
    auto candidate = filename;
    for (int copy = 1; copy <= 10000; ++copy) {
        const auto path = folder.filePath(candidate);
        const QFileInfo file(path);
        if (!file.exists() && !file.isSymLink() && !reserved.contains(path))
            return QUrl::fromLocalFile(path);
        const auto number = QString(" (%1)").arg(copy);
        candidate = extension > 0 ? filename.left(extension) + number + filename.mid(extension) : filename + number;
    }
    return {};
}

QVariantMap Workspace::downloadTarget(const QUrl &file) const {
    const QFileInfo target(file.toLocalFile());
    if (!file.isLocalFile() || !file.host().isEmpty() || !target.isAbsolute() || target.isDir() || target.isSymLink())
        return {};
    const QFileInfo parent(target.absolutePath());
    const auto directory = parent.canonicalFilePath();
    if (!parent.isDir() || directory.isEmpty() || target.fileName().isEmpty()
            || target.fileName() == "." || target.fileName() == "..")
        return {};
    return {{"name", target.fileName()}, {"directory", directory}, {"path", QDir(directory).filePath(target.fileName())}};
}

QVariantList Workspace::downloadHistory() const {
    return settings.value("downloads").toList();
}

QVariantMap Workspace::recordDownload(const QString &directory, const QString &name, const QString &state, bool keep) {
    const QFileInfo target(QDir(directory), name);
    const QVariantMap entry{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"name", target.fileName()},
        {"path", target.absoluteFilePath()}, {"folder", QUrl::fromLocalFile(target.absolutePath())}, {"state", state},
        {"date", QDateTime::currentDateTime()}};
    if (keep) {
        auto history = downloadHistory();
        history.prepend(entry);
        if (history.size() > 100)
            history.resize(100);
        settings.setValue("downloads", history);
        emit downloadHistoryChanged();
    }
    return entry;
}

void Workspace::forgetDownload(const QString &id) {
    auto entries = downloadHistory();
    const auto entry = std::find_if(entries.begin(), entries.end(), [&id](const QVariant &value) {
        return value.toMap().value("id").toString() == id;
    });
    if (entry == entries.end())
        return;
    entries.erase(entry);
    settings.setValue("downloads", entries);
    emit downloadHistoryChanged();
}

bool Workspace::beginSession() {
    if (m_privateMode)
        return false;
    const bool interrupted = settings.value("sessionOpen", false).toBool();
    settings.setValue("sessionOpen", true);
    settings.sync();
    return interrupted;
}

void Workspace::finishSession() {
    if (m_privateMode)
        return;
    settings.remove("sessionOpen");
    settings.sync();
}

void Workspace::saveSession(const QStringList &urls) {
    QVariantList tabs;
    for (const auto &url : urls)
        tabs.append(QVariantMap{{"url", url}, {"pinned", false}});
    saveSessionTabs(tabs);
}

QVariantList Workspace::normalizedSessionTabs(const QVariantList &tabs) const {
    QVariantList valid;
    bool hasActive = false;
    bool hasSplit = false;
    QHash<int, QVariantMap> groups;
    for (const auto &tab : tabs) {
        if (valid.size() == 30)
            break;
        const auto entry = tab.toMap();
        const auto url = entry.value("url").toString();
        if (!isWebUrl(QUrl(url)))
            continue;
        const bool pinned = entry.value("pinned").toBool();
        QVariantMap restored{{"url", url}, {"pinned", pinned}};
        const auto owner = entry.value("ownerChat").toString();
        const auto ownerId = QUuid::fromString(owner);
        const bool hasOwner = !pinned && !ownerId.isNull() && ownerId.toString(QUuid::WithoutBraces) == owner;
        if (hasOwner)
            restored["ownerChat"] = owner;
        const auto group = entry.value("group").toMap();
        const auto id = group.value("id").toInt();
        const auto name = group.value("name").toString().trimmed().left(40);
        const QColor color(group.value("color").toString());
        if (!pinned && !hasOwner && id > 0 && !name.isEmpty() && color.isValid()) {
            if (!groups.contains(id))
                groups.insert(id, {{"id", id}, {"name", name}, {"color", color.name()},
                                   {"collapsed", group.value("collapsed").toBool()}});
            restored["group"] = groups.value(id);
        }
        // Selection follows the tab even when pinned entries move to the front.
        if (!hasOwner && !hasActive && entry.value("active").toBool()) {
            restored["active"] = true;
            hasActive = true;
        } else if (!hasOwner && !hasSplit && entry.value("split").toBool()) {
            restored["split"] = true;
            hasSplit = true;
        }
        valid.append(restored);
    }
    std::stable_partition(valid.begin(), valid.end(), [](const QVariant &entry) {
        return entry.toMap().value("pinned").toBool();
    });
    return valid;
}

void Workspace::saveSessionTabs(const QVariantList &tabs) {
    if (m_privateMode)
        return;
    const auto valid = normalizedSessionTabs(tabs);
    if (valid == settings.value("sessionTabs").toList() && settings.contains("sessionTabs"))
        return;
    QStringList urls;
    for (const auto &tab : valid)
        urls.append(tab.toMap().value("url").toString());
    settings.setValue("sessionTabs", valid);
    settings.setValue("session", urls);
    settings.sync();
    emit changed();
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

bool Workspace::hasCompanion(const QString &name) const {
    const auto entries = companions();
    return std::any_of(entries.cbegin(), entries.cend(), [&name](const QVariant &entry) {
        return entry.toMap().value("name").toString() == name;
    });
}

void Workspace::selectCompanion(const QString &name) {
    if (!name.isEmpty() && !hasCompanion(name))
        return;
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
    if (m_browserSettings) {
        const QUrl configured = m_browserSettings->searchUrl(value);
        if (isWebUrl(configured))
            return configured;
    }
    QUrl search("https://duckduckgo.com/");
    QUrlQuery query;
    query.addQueryItem("q", value);
    search.setQuery(query);
    return search;
}

void Workspace::setBrowserSettings(BrowserSettings *browserSettings) {
    m_browserSettings = browserSettings;
}

void Workspace::setPrivateMode(bool enabled) {
    if (m_privateMode == enabled)
        return;
    m_privateMode = enabled;
    emit changed();
    emit savedDelegationsChanged();
}

QVariantMap Workspace::folderExcerpt(const QUrl &folderUrl) const {
    return DocumentAttachments::readFolder(folderUrl);
}

int Workspace::importBookmarks(const QVariantList &entries) {
    if (m_privateMode || entries.isEmpty())
        return 0;
    auto existing = bookmarks();
    QSet<QString> seen;
    for (const auto &entry : existing)
        seen.insert(entry.toMap().value("url").toString());
    int added = 0;
    for (const auto &item : entries) {
        if (existing.size() >= 5000)
            break;
        const auto row = item.toMap();
        const QUrl url(row.value("url").toString().trimmed(), QUrl::StrictMode);
        if (!isWebUrl(url))
            continue;
        const auto canonical = url.toString();
        if (seen.contains(canonical))
            continue;
        seen.insert(canonical);
        existing.append(pageEntry(url, row.value("title").toString()));
        ++added;
    }
    if (added > 0) {
        settings.setValue("bookmarks", existing);
        settings.sync();
        emit changed();
    }
    return added;
}

int Workspace::importHistory(const QVariantList &entries) {
    if (m_privateMode || entries.isEmpty())
        return 0;
    auto existing = history();
    QSet<QString> seen;
    for (const auto &entry : existing)
        seen.insert(entry.toMap().value("url").toString());
    int added = 0;
    for (const auto &item : entries) {
        if (existing.size() >= 5000)
            break;
        const auto row = item.toMap();
        const QUrl url(row.value("url").toString().trimmed(), QUrl::StrictMode);
        if (!isWebUrl(url))
            continue;
        const auto canonical = url.toString();
        if (seen.contains(canonical))
            continue;
        seen.insert(canonical);
        existing.append(pageEntry(url, row.value("title").toString()));
        ++added;
    }
    if (added > 0) {
        settings.setValue("history", existing);
        settings.sync();
        emit changed();
    }
    return added;
}

void Workspace::clearHistory() {
    if (m_privateMode)
        return;
    settings.remove("history");
    settings.sync();
    emit changed();
}

void Workspace::clearSitePermissions() {
    if (m_privateMode)
        return;
    settings.remove("sitePermissions");
    settings.sync();
    emit sitePermissionsChanged();
}

void Workspace::clearDownloadHistory() {
    if (m_privateMode)
        return;
    settings.remove("downloads");
    settings.sync();
    emit downloadHistoryChanged();
}

void Workspace::clearReports() {
    if (m_privateMode)
        return;
    settings.remove("reports");
    settings.sync();
    emit changed();
}

void Workspace::reset() {
    if (m_privateMode)
        return;
    const QString path = settings.fileName();
    settings.clear();
    settings.sync();
    if (!path.isEmpty())
        QFile::remove(path);
    emit changed();
    emit memoryChanged();
    emit savedDelegationsChanged();
    emit downloadPreferencesChanged();
    emit downloadHistoryChanged();
    emit sitePermissionsChanged();
    emit browserPermissionsChanged();
    emit tokenUsageChanged();
}

bool Workspace::sameOrigin(const QUrl &left, const QUrl &right) const {
    if (!isWebUrl(left) || !isWebUrl(right) || left.scheme() != right.scheme() || left.host() != right.host())
        return false;
    const int defaultPort = left.scheme() == "https" ? 443 : 80;
    return left.port(defaultPort) == right.port(defaultPort);
}

QString Workspace::researchScript(bool selectionOnly, bool includeLinks) const {
    QFile script(":/research-page.js");
    if (!script.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(script.readAll()).trimmed()
        + QStringLiteral("(%1, %2)").arg(selectionOnly ? "true" : "false", includeLinks ? "true" : "false");
}

QVariantMap Workspace::documentExcerpt(const QUrl &fileUrl) const {
    if (!fileUrl.isLocalFile() || !fileUrl.host().isEmpty())
        return {{"error", tr("Choose a local text document.")}};
    const QFileInfo info(fileUrl.toLocalFile());
    const QStringList extensions{"txt", "md", "csv", "tsv", "json", "log", "yaml", "yml"};
    if (!info.isAbsolute() || !info.isFile() || !extensions.contains(info.suffix().toLower()))
        return {{"error", tr("Could not attach %1. Use a UTF-8 text document.").arg(info.fileName())}};

    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {{"error", tr("Could not read %1.").arg(info.fileName())}};
    const auto bytes = file.read(16004);
    auto decode = QStringDecoder(QStringDecoder::Utf8);
    const QString text = decode(bytes);
    if (file.error() != QFileDevice::NoError || decode.hasError() || text.contains(QChar::Null) || text.trimmed().isEmpty())
        return {{"error", tr("Could not read UTF-8 text from %1.").arg(info.fileName())}};
    return {{"title", info.fileName().left(200)}, {"text", text.left(4000)},
            {"truncated", text.size() > 4000 || !file.atEnd()}};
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

QVariantList Workspace::sitePermissions() const {
    return settings.value("sitePermissions").toList();
}

QVariantMap Workspace::normalizeBrowserPermissions(const QVariantMap &permissions) {
    QVariantMap options{{"worker_link", "allow"}, {"navigate", "ask"}, {"switch_tab", "ask"},
        {"scroll", "ask"}, {"select", "ask"}, {"type", "ask"}, {"click", "ask"}};
    for (auto it = options.begin(); it != options.end(); ++it) {
        const auto choice = permissions.value(it.key()).toString();
        if (choice == "ask" || choice == "allow" || choice == "block")
            it.value() = choice;
    }
    return options;
}

QVariantMap Workspace::defaultBrowserPermissions() const {
    return normalizeBrowserPermissions({});
}

QVariantMap Workspace::autonomousPermissions(const QVariantMap &permissions, bool includeWorkers) const {
    auto choices = normalizeBrowserPermissions(permissions);
    for (auto it = choices.begin(); it != choices.end(); ++it) {
        if (it.value() == "ask" && (includeWorkers || it.key() != "worker_link"))
            it.value() = "allow";
    }
    return choices;
}

QString Workspace::browserOrigin(const QUrl &url) const {
    return isWebUrl(url) ? permissionOrigin(url).toString() : QString();
}

QVariantMap Workspace::browserPermissions() const {
    return normalizeBrowserPermissions(settings.value("browserPermissions").toMap());
}

bool Workspace::saveBrowserPermissions(const QVariantMap &permissions) {
    settings.setValue("browserPermissions", normalizeBrowserPermissions(permissions));
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;
    emit browserPermissionsChanged();
    return true;
}

QString Workspace::browserActionDecision(const QVariantMap &permissions, const QVariantMap &action,
                                         const QVariantList &controls) const {
    const auto kind = action.value("kind").toString();
    if (kind == "save_item")
        return QStringLiteral("allow");
    if (kind == "manual_step" || kind == "ask_user")
        return QStringLiteral("ask");
    const auto effectiveKind = (kind == "press_key") ? QStringLiteral("type")
        : (kind == "go_back") ? QStringLiteral("navigate") : kind;
    const auto choices = normalizeBrowserPermissions(permissions);
    const auto decision = choices.value(effectiveKind, "ask").toString();
    if (decision == "block")
        return decision;
    // History destinations are unknown. Activation keys can submit or activate
    // a focused control, even without an explicit click in the model's plan.
    if (kind == "go_back")
        return "ask";
    if (kind != "click" && kind != "type" && kind != "select" && kind != "press_key")
        return decision;
    for (const auto &entry : controls) {
        const auto control = entry.toMap();
        if (control.value("id").toInt() != action.value("target").toInt())
            continue;
        const auto controlKind = control.value("kind").toString();
        if (kind == "press_key") {
            const auto targetChoice = choices.value(controlKind, "ask").toString();
            if (targetChoice != "allow")
                return targetChoice;
            const auto key = action.value("value").toString();
            if (key == "Enter" || key == "Space")
                return "ask";
        } else if (controlKind != kind) {
            return "ask";
        }
        if (control.contains("link") && choices.value("navigate") == "block")
            return "block";
        return control.value("reviewRequired", true).toBool() ? QString("ask") : decision;
    }
    return "ask";
}

QStringList Workspace::requestedSites(const QString &goal) const {
    static const QRegularExpression words(R"site([^\s<>()"\[\]{}]+)site");
    static const QRegularExpression domain(R"(\A(?:[a-z0-9][a-z0-9-]*\.)+[a-z]{2,}(?::[0-9]{1,5})?(?:/[^\s]*)?\z)",
        QRegularExpression::CaseInsensitiveOption);
    QStringList sites;
    auto matches = words.globalMatch(goal);
    while (matches.hasNext() && sites.size() < 12) {
        auto text = matches.next().captured();
        while (!text.isEmpty() && QStringLiteral(".,;:!?").contains(text.back()))
            text.chop(1);
        if (domain.match(text).hasMatch())
            text.prepend("https://");
        const QUrl url(text, QUrl::StrictMode);
        if (isWebUrl(url)) {
            const auto origin = permissionOrigin(url).toString();
            if (!sites.contains(origin))
                sites.append(origin);
        }
    }
    return sites;
}

bool Workspace::canRememberSitePermission(int type) const {
    using Type = QWebEnginePermission::PermissionType;
    return QMetaEnum::fromType<Type>().valueToKey(type)
        && QWebEnginePermission::isPersistent(static_cast<Type>(type));
}

QString Workspace::sitePermission(const QUrl &url, int type) const {
    if (!isWebUrl(url) || !canRememberSitePermission(type))
        return {};
    const auto origin = permissionOrigin(url);
    for (const auto &entry : sitePermissions()) {
        const auto row = entry.toMap();
        if (row.value("origin").toUrl() == origin && row.value("type").toInt() == type)
            return row.value("decision").toString();
    }
    return {};
}

bool Workspace::setSitePermission(const QUrl &url, int type, const QString &decision) {
    if (!isWebUrl(url) || !canRememberSitePermission(type)
        || (!decision.isEmpty() && decision != "allow" && decision != "block"))
        return false;
    const auto origin = permissionOrigin(url);
    auto entries = sitePermissions();
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const QVariant &entry) {
        const auto row = entry.toMap();
        return row.value("origin").toUrl() == origin && row.value("type").toInt() == type;
    }), entries.end());
    if (!decision.isEmpty())
        entries.prepend(QVariantMap{{"origin", origin}, {"type", type}, {"decision", decision}});
    settings.setValue("sitePermissions", entries);
    settings.sync();
    emit sitePermissionsChanged();
    return settings.status() == QSettings::NoError;
}

bool Workspace::isBookmarked(const QUrl &url) const {
    for (const auto &entry : bookmarks())
        if (entry.toMap().value("url").toString() == url.toString())
            return true;
    return false;
}

void Workspace::toggleBookmark(const QUrl &url, const QString &title) {
    if (m_privateMode || !isWebUrl(url))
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

bool Workspace::saveWorkflow(const QString &title, const QString &goal, const QString &mode,
                             const QString &scope, const QString &id) {
    const auto name = title.trimmed().left(160);
    if (name.isEmpty() || goal.trimmed().isEmpty() || !QStringList{"auto", "operate", "ask", "research", "delegate"}.contains(mode)
            || (!scope.isEmpty() && !hasCompanion(scope)))
        return false;
    auto entries = workflows();
    const auto sameName = std::find_if(entries.begin(), entries.end(), [&](const QVariant &value) {
        const auto skill = value.toMap();
        return skill.value("title").toString() == name && skill.value("scope").toString() == scope;
    });
    const auto target = id.isEmpty() ? sameName : std::find_if(entries.begin(), entries.end(), [&](const QVariant &value) {
        return value.toMap().value("id").toString() == id;
    });
    if ((!id.isEmpty() && target == entries.end()) || (sameName != entries.end() && sameName != target))
        return false;
    const auto key = target == entries.end() ? QUuid::createUuid().toString(QUuid::WithoutBraces)
        : target->toMap().value("id").toString();
    if (target != entries.end())
        entries.erase(target);
    entries.prepend(QVariantMap{{"id", key}, {"title", name}, {"goal", goal.left(4000)}, {"mode", mode}, {"scope", scope}});
    settings.setValue("workflows", entries);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;
    emit changed();
    return true;
}

bool Workspace::removeWorkflow(const QString &id) {
    auto entries = workflows();
    if (id.isEmpty() || !entries.removeIf([&id](const QVariant &value) { return value.toMap().value("id").toString() == id; }))
        return false;
    settings.setValue("workflows", entries);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;
    emit changed();
    return true;
}

static QVariantMap journalEntry(const QString &goal, const QString &mode, const QString &state,
                                const QString &result, const QString &chatId) {
    return {
        {"title", goal.simplified().left(160)},
        {"goal", goal.left(4000)},
        {"mode", mode},
        {"state", state},
        {"chatId", chatId},
        {"body", result.left(32000)},
        {"date", QDateTime::currentDateTime().toString(Qt::ISODate)}
    };
}

void Workspace::recordRun(const QString &goal, const QString &mode, const QString &state, const QString &result,
                          const QString &chatId) {
    if (!goal.trimmed().isEmpty())
        remember("runs", journalEntry(goal, mode, state, result, chatId), 60);
}

void Workspace::recordRoutineRun(const QVariantMap &routine, const QString &result, const QString &chatId) {
    auto entry = journalEntry(routine.value("question").toString(), "research",
                              routine.value("state").toString(), result, chatId);
    entry["routineId"] = routine.value("id");
    entry["routineName"] = routine.value("name");
    entry["companion"] = routine.value("companion").toString();
    // Never copy the saved instructions into the task journal.
    const auto run = routine.value("run").toMap();
    for (const auto *key : {"runId", "provider", "model", "effort", "scheduled", "startedAt", "trigger", "matchedAt"})
        if (run.contains(key))
            entry[key] = run.value(key);
    remember("runs", entry, 60);
    settings.sync();
}

QString Workspace::saveDelegation(const QString &id, const QVariantMap &plan) {
    const auto goal = plan.value("goal").toString().trimmed().left(4000);
    const auto chatId = plan.value("chatId").toString();
    if (goal.isEmpty() || QUuid::fromString(chatId).isNull())
        return {};

    QVariantList assignments;
    const auto workers = plan.value("assignments").toList();
    for (const auto &value : workers) {
        const auto worker = value.toMap();
        const auto name = worker.value("name").toString().trimmed().left(80);
        const auto objective = worker.value("objective").toString().trimmed().left(2400);
        const auto start = worker.value("url").toString();
        if (assignments.size() == 3)
            break;
        if (name.isEmpty() || objective.isEmpty() || start.size() > 2000 || !isWebUrl(QUrl(start)))
            continue;

        const auto checkpoint = worker.value("checkpoint").toMap();
        QVariantList observations;
        for (const auto &item : checkpoint.value("observations").toList()) {
            if (observations.size() == 3)
                break;
            const auto observation = item.toMap();
            const QUrl page(observation.value("page").toString());
            const auto findings = observation.value("findings").toString().left(1300);
            if (sameOrigin(QUrl(start), page) && !findings.isEmpty())
                observations.append(QVariantMap{
                    {"page", page.adjusted(QUrl::RemoveQuery | QUrl::RemoveFragment).toString()}, {"findings", findings}
                });
        }
        const auto next = checkpoint.value("nextPage").toString();
        const QUrl resumeUrl(next);
        const bool canContinue = observations.size() < 3 && next.size() <= 2000
            && sameOrigin(QUrl(start), resumeUrl) && !resumeUrl.hasQuery() && !resumeUrl.hasFragment();
        QVariantMap interaction;
        const auto request = checkpoint.value("interaction").toMap();
        const auto kind = request.value("kind").toString();
        const auto message = request.value("message").toString().trimmed().left(500);
        if (canContinue && (kind == "ask_user" || kind == "manual_step") && !message.isEmpty()
                && QUrl(request.value("page").toString()) == resumeUrl)
            interaction = {{"kind", kind}, {"message", message}, {"page", next}};
        QVariantList userFeedback;
        for (const auto &item : checkpoint.value("userFeedback").toList().mid(0, 4)) {
            const auto response = item.toMap();
            userFeedback.append(QVariantMap{{"request", response.value("request").toString().left(500)},
                {"reply", response.value("reply").toString().left(800)}, {"continued", response.value("continued").toBool()}});
        }
        QStringList controlSteps;
        for (const auto &item : checkpoint.value("controlSteps").toStringList().mid(0, 6))
            controlSteps.append(item.left(360));
        assignments.append(QVariantMap{{"name", name}, {"objective", objective}, {"url", start},
            {"checkpoint", QVariantMap{{"observations", observations}, {"nextPage", canContinue ? next : QString()},
                {"complete", !observations.isEmpty() && checkpoint.value("complete").toBool()},
                {"interaction", interaction}, {"userFeedback", userFeedback}, {"controlSteps", controlSteps}}}});
    }
    if (assignments.size() < 2)
        return {};

    QVariantList sources;
    for (const auto &value : plan.value("sources").toList().mid(0, 6)) {
        const auto source = value.toMap();
        sources.append(QVariantMap{{"name", source.value("name").toString().left(200)},
            {"page", source.value("page").toString().left(4000)}, {"text", source.value("text").toString().left(12000)}});
    }

    const auto planId = QUuid::fromString(id).isNull() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : id;
    if (m_privateMode)
        return {};
    auto history = savedDelegations();
    history.removeIf([&](const QVariant &entry) { return entry.toMap().value("planId").toString() == planId; });
    history.prepend(QVariantMap{{"planId", planId}, {"chatId", chatId}, {"goal", goal},
        {"title", goal.simplified().left(160)}, {"mode", "delegate"}, {"date", QDateTime::currentDateTime()},
        {"requestedMode", plan.value("requestedMode").toString() == "auto" ? "auto" : "delegate"},
        {"browserPermissions", normalizeBrowserPermissions(plan.value("browserPermissions").toMap())},
        {"body", plan.value("body").toString().left(42000)}, {"summary", plan.value("summary").toString().left(8000)},
        {"instructions", plan.value("instructions").toString().left(4000)},
        {"previousTurns", plan.value("previousTurns").toString().left(12000)},
        {"useMemory", plan.value("useMemory").toBool()}, {"memoryOwner", plan.value("memoryOwner").toString().left(60)},
        {"sources", sources}, {"assignments", assignments}});
    if (history.size() > 60)
        history.resize(60);
    settings.setValue("savedDelegations", history);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return {};
    emit savedDelegationsChanged();
    return planId;
}

void Workspace::forgetDelegations(const QString &id, bool byChat) {
    if (m_privateMode || id.isEmpty())
        return;
    auto history = savedDelegations();
    const auto key = byChat ? "chatId" : "planId";
    if (!history.removeIf([&](const QVariant &entry) { return entry.toMap().value(key).toString() == id; }))
        return;
    settings.setValue("savedDelegations", history);
    settings.sync();
    emit savedDelegationsChanged();
}

void Workspace::saveReport(const QString &title, const QString &body, const QString &chatId, const QVariantMap &table) {
    if (body.trimmed().isEmpty())
        return;
    QVariantMap entry{{"title", title.left(200)}, {"body", body.left(64000)}, {"chatId", chatId},
        {"date", QDateTime::currentDateTime().toString(Qt::ISODate)}};
    if (const auto normalized = ResultTable::normalize(table); !normalized.isEmpty())
        entry["table"] = normalized;
    remember("reports", entry, 30);
}

bool Workspace::updateReportTable(const QString &title, const QString &date, const QVariantMap &table) {
    if (m_privateMode || date.isEmpty())
        return false;
    const auto normalized = ResultTable::normalize(table);
    if (normalized.isEmpty())
        return false;
    auto entries = reports();
    for (int i = 0; i < entries.size(); ++i) {
        auto entry = entries.at(i).toMap();
        if (entry.value("date").toString() == date && entry.value("title").toString() == title) {
            entry["table"] = normalized;
            entries[i] = entry;
            settings.setValue("reports", entries);
            settings.sync();
            if (settings.status() != QSettings::NoError)
                return false;
            emit changed();
            return true;
        }
    }
    return false;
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
    if (m_privateMode || meetingId.isEmpty())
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

QString Workspace::workerScript() const {
    return QStringLiteral(R"((() => {
        const evidence = %1;
        if (!evidence)
            return null;
        const actions = %2;
        const controls = actions.controls.filter(control => !control.link).slice(0, 35)
            .map(control => control.options ? {...control, options: control.options.slice(0, 8)} : control);
        return {...evidence, controls, actionSnapshot: actions.id};
    })())").arg(researchScript(), pageScript());
}

QString Workspace::pageControlDescription(const QVariantMap &action, const QVariantList &controls) const {
    const auto kind = action.value("kind").toString();
    const auto value = action.value("value").toString();
    if (kind == "scroll") {
        if (value == "down")
            return tr("Scroll down");
        if (value == "up")
            return tr("Scroll up");
        return {};
    }
    if (kind == "go_back")
        return tr("Go back to the previous page");
    if (kind == "press_key") {
        static const QStringList kAllowedKeys{
            QStringLiteral("Enter"), QStringLiteral("Escape"), QStringLiteral("Tab"),
            QStringLiteral("ArrowDown"), QStringLiteral("ArrowUp"), QStringLiteral("Space")
        };
        if (!kAllowedKeys.contains(value))
            return {};
        const auto target = action.value("target").toInt();
        if (target > 0) {
            for (const auto &entry : controls) {
                const auto control = entry.toMap();
                if (control.value("id").toInt() == target)
                    return tr("Press %1 on “%2”").arg(value, control.value("label").toString());
            }
            return {};
        }
        return tr("Press %1").arg(value);
    }
    const auto target = action.value("target").toInt();
    for (const auto &entry : controls) {
        const auto control = entry.toMap();
        if (control.value("id").toInt() != target || control.value("kind").toString() != kind)
            continue;
        const auto label = control.value("label").toString();
        if (kind == "click") {
            const auto link = control.value("link").toString();
            return link.isEmpty() ? tr("Click “%1”").arg(label) : tr("Click “%1” at %2").arg(label, link);
        }
        if (kind == "type" && value.size() <= 500)
            return tr("Type “%1” into “%2”").arg(value, label);
        if (kind == "select") {
            for (const auto &entry : control.value("options").toList()) {
                const auto option = entry.toMap();
                if (option.value("value").toString() == value)
                    return tr("Choose “%1” in “%2”").arg(option.value("label").toString(), label);
            }
        }
        break;
    }
    return {};
}

QString Workspace::exportReport(const QString &title, const QString &body, bool pdf, const QVariantMap &table) const {
    const auto directory = downloadDirectory();
    if (directory.isEmpty() || body.trimmed().isEmpty() || !QDir().mkpath(directory))
        return {};
    const auto fileName = "waypoint-" + QDateTime::currentDateTime().toString("yyyyMMdd")
        + "-" + QUuid::createUuid().toString(QUuid::Id128).left(12) + (pdf ? ".pdf" : ".md");
    const auto path = QDir(directory).filePath(fileName);
    return ReportExport::write(path, title, body + tableText(table), pdf) ? path : QString();
}

QString Workspace::exportReportHtml(const QString &title, const QString &body, const QVariantMap &table) const {
    const auto directory = downloadDirectory();
    if (directory.isEmpty() || (body.trimmed().isEmpty() && ResultTable::normalize(table).isEmpty()) || !QDir().mkpath(directory))
        return {};
    const auto fileName = QStringLiteral("waypoint-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd"))
        + QStringLiteral("-") + QUuid::createUuid().toString(QUuid::Id128).left(12) + QStringLiteral(".html");
    const auto path = QDir(directory).filePath(fileName);
    return ReportExport::writeHtml(path, title, body, table, tr("Source")) ? path : QString();
}

QString Workspace::exportReportSlides(const QString &title, const QString &body, const QVariantMap &table) const {
    const auto directory = downloadDirectory();
    if (directory.isEmpty() || (body.trimmed().isEmpty() && ResultTable::normalize(table).isEmpty()) || !QDir().mkpath(directory))
        return {};
    const auto fileName = QStringLiteral("waypoint-slides-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd"))
        + QStringLiteral("-") + QUuid::createUuid().toString(QUuid::Id128).left(12) + QStringLiteral(".html");
    const auto path = QDir(directory).filePath(fileName);
    return ReportExport::writeSlidesHtml(path, title, body, table, tr("Source")) ? path : QString();
}

QString Workspace::tableText(const QVariantMap &table) const {
    const auto text = ResultTable::markdown(table, tr("Source"));
    return text.isEmpty() ? QString() : "\n\n" + text;
}

QString Workspace::tableCsv(const QVariantMap &table) const {
    return ResultTable::csv(table, tr("Source"));
}

QString Workspace::exportTable(const QVariantMap &table) const {
    const auto data = tableCsv(table).toUtf8();
    const auto directory = downloadDirectory();
    if (data.isEmpty() || directory.isEmpty() || !QDir().mkpath(directory))
        return {};
    const auto path = QDir(directory).filePath("waypoint-table-" + QUuid::createUuid().toString(QUuid::Id128) + ".csv");
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit() ? path : QString();
}

void Workspace::copy(const QString &text) const {
    QGuiApplication::clipboard()->setText(text);
}

void Workspace::recordTokenUsage(const QString &category, const QString &chatId, const QVariantMap &usage) {
    constexpr qint64 maxReportedTokens = 1000000000;
    const auto input = usage.value("input_tokens", -1).toLongLong();
    const auto output = usage.value("output_tokens", -1).toLongLong();
    if (!usageCategories.contains(category) || input < 0 || output < 0 || (input == 0 && output == 0)
        || input > maxReportedTokens || output > maxReportedTokens)
        return;
    const auto cached = std::clamp<qint64>(usage.value("cached_input_tokens").toLongLong(), 0, input);
    const auto providerId = AgentProvider::normalizeProviderId(usage.value("provider").toString());
    const QString providerKey = providerId.isEmpty() ? AgentProvider::defaultProviderId() : providerId;
    const QVariantMap counts{{"input", input}, {"cached", cached}, {"output", output}, {"calls", 1}};
    const auto now = QDate::currentDate();
    const auto date = now.toString(Qt::ISODate);
    settings.beginGroup("tokenUsage");
    auto daily = settings.value(date).toMap();
    auto profile = daily.value("profile").toMap();
    auto group = profile.value(category).toMap();
    addUsage(group, counts);
    profile[category] = group;
    daily["profile"] = profile;
    auto providers = daily.value("providers").toMap();
    auto providerGroup = providers.value(providerKey).toMap();
    addUsage(providerGroup, counts);
    providers[providerKey] = providerGroup;
    daily["providers"] = providers;
    if (const auto id = QUuid::fromString(chatId); !id.isNull()) {
        auto chats = daily.value("chats").toMap();
        const auto key = id.toString(QUuid::WithoutBraces);
        auto chat = chats.value(key).toMap();
        auto chatGroup = chat.value(category).toMap();
        addUsage(chatGroup, counts);
        chat[category] = chatGroup;
        chats[key] = chat;
        daily["chats"] = chats;
        auto chatProviders = daily.value("chatProviders").toMap();
        auto chatProv = chatProviders.value(key).toMap();
        auto chatProvGroup = chatProv.value(providerKey).toMap();
        addUsage(chatProvGroup, counts);
        chatProv[providerKey] = chatProvGroup;
        chatProviders[key] = chatProv;
        daily["chatProviders"] = chatProviders;
    }
    settings.setValue(date, daily);
    const auto cutoff = now.addDays(-29).toString(Qt::ISODate);
    for (const auto &day : settings.childKeys())
        if (day < cutoff)
            settings.remove(day);
    settings.endGroup();
    settings.sync();
    emit tokenUsageChanged();
}

QVariantMap Workspace::tokenUsage(int days, const QString &chatId) const {
    const auto today = QDate::currentDate();
    QVariantMap totals;
    QMap<QString, QVariantMap> categories;
    QMap<QString, QVariantMap> byProvider;
    QVariantList daily;
    for (int offset = std::clamp(days, 1, 30) - 1; offset >= 0; --offset) {
        const auto date = today.addDays(-offset).toString(Qt::ISODate);
        const auto entry = settings.value("tokenUsage/" + date).toMap();
        const auto groups = chatId.isEmpty() ? entry.value("profile").toMap() :
            entry.value("chats").toMap().value(chatId).toMap();
        QVariantMap day{{"date", date}};
        for (auto group = groups.cbegin(); group != groups.cend(); ++group) {
            const auto counts = group.value().toMap();
            addUsage(totals, counts);
            addUsage(day, counts);
            addUsage(categories[group.key()], counts);
        }
        const auto provGroups = chatId.isEmpty() ? entry.value("providers").toMap()
            : entry.value("chatProviders").toMap().value(chatId).toMap();
        for (auto prov = provGroups.cbegin(); prov != provGroups.cend(); ++prov)
            addUsage(byProvider[prov.key()], prov.value().toMap());
        daily.append(day);
    }
    QVariantList breakdown;
    for (const auto &category : usageCategories) {
        if (!categories.contains(category))
            continue;
        auto stats = categories.value(category);
        stats["category"] = category;
        breakdown.append(stats);
    }
    QVariantList providerBreakdown;
    for (const auto &pid : AgentProvider::providerIds()) {
        if (!byProvider.contains(pid))
            continue;
        auto stats = byProvider.value(pid);
        stats["provider"] = pid;
        stats["label"] = AgentProvider::displayName(pid);
        providerBreakdown.append(stats);
    }
    return {{"totals", totals}, {"categories", breakdown}, {"providers", providerBreakdown}, {"days", daily}};
}

void Workspace::remember(const QString &key, const QVariantMap &entry, int maximum) {
    if (m_privateMode)
        return;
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
