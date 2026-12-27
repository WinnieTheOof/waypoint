#include "browsersettings.h"

#include <QDir>
#include <QFileInfo>
#include <QKeyCombination>
#include <QKeySequence>
#include <QList>
#include <QPair>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <algorithm>

namespace {
struct SearchEngineSpec {
    const char *id;
    const char *label;
    const char *urlTemplate;
};

constexpr SearchEngineSpec kBuiltInEngines[] = {
    {"duckduckgo", "DuckDuckGo", "https://duckduckgo.com/?q=%s"},
    {"google", "Google", "https://www.google.com/search?q=%s"},
    {"kagi", "Kagi", "https://kagi.com/search?q=%s"},
    {"bing", "Bing", "https://www.bing.com/search?q=%s"},
    {"startpage", "Startpage", "https://www.startpage.com/do/search?q=%s"},
};

struct ShortcutSpec {
    const char *id;
    const char *defaultSequence;
};

constexpr ShortcutSpec kShortcutSpecs[] = {
    {"addressBar", "Ctrl+L"},
    {"newTab", "Ctrl+T"},
    {"closeTab", "Ctrl+W"},
    {"reopenTab", "Ctrl+Shift+T"},
    {"reload", "Ctrl+R"},
    {"find", "Ctrl+F"},
    {"bookmark", "Ctrl+D"},
    {"companion", "Ctrl+J"},
    {"chats", "Ctrl+Shift+J"},
    {"downloads", "Ctrl+Shift+Y"},
    {"meetings", "Ctrl+Shift+M"},
    {"split", "Ctrl+Shift+S"},
    {"universalSearch", "Ctrl+K"},
    {"settings", "Ctrl+,"},
};

bool hasDisallowedUrlCharacters(const QString &value) {
    for (const QChar ch : value) {
        if (ch.isSpace() || ch.category() == QChar::Other_Control)
            return true;
    }
    return false;
}

bool isSafeHttpUrl(const QUrl &url) {
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
        && (url.scheme() == QStringLiteral("https") || url.scheme() == QStringLiteral("http"));
}

QString shortcutLabel(const QString &action) {
    if (action == QStringLiteral("addressBar"))
        return BrowserSettings::tr("Focus address bar");
    if (action == QStringLiteral("newTab"))
        return BrowserSettings::tr("New tab");
    if (action == QStringLiteral("closeTab"))
        return BrowserSettings::tr("Close tab");
    if (action == QStringLiteral("reopenTab"))
        return BrowserSettings::tr("Reopen closed tab");
    if (action == QStringLiteral("reload"))
        return BrowserSettings::tr("Reload page");
    if (action == QStringLiteral("find"))
        return BrowserSettings::tr("Find on page");
    if (action == QStringLiteral("bookmark"))
        return BrowserSettings::tr("Toggle bookmark");
    if (action == QStringLiteral("companion"))
        return BrowserSettings::tr("Toggle companion");
    if (action == QStringLiteral("chats"))
        return BrowserSettings::tr("Open chat history");
    if (action == QStringLiteral("downloads"))
        return BrowserSettings::tr("Open downloads");
    if (action == QStringLiteral("meetings"))
        return BrowserSettings::tr("Open meetings");
    if (action == QStringLiteral("split"))
        return BrowserSettings::tr("Toggle split view");
    if (action == QStringLiteral("universalSearch"))
        return BrowserSettings::tr("Universal search");
    if (action == QStringLiteral("settings"))
        return BrowserSettings::tr("Open settings");
    return action;
}

QString defaultShortcutFor(const QString &action) {
    for (const auto &spec : kShortcutSpecs) {
        if (action == QLatin1String(spec.id))
            return QString::fromLatin1(spec.defaultSequence);
    }
    return {};
}

QString builtInTemplateFor(const QString &engineId) {
    for (const auto &spec : kBuiltInEngines) {
        if (engineId == QLatin1String(spec.id))
            return QString::fromLatin1(spec.urlTemplate);
    }
    return QString::fromLatin1(kBuiltInEngines[0].urlTemplate);
}

struct SettingsCatalogEntry {
    QString id;
    QString title;
    QString description;
    QString section;
    QString route;
    QStringList keywords;
};
} // namespace

BrowserSettings::BrowserSettings(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent)
    , m_privateMode(privateMode)
    , m_searchEngine(QStringLiteral("duckduckgo"))
    , m_startupBehavior(QStringLiteral("restore")) {
    for (const auto &spec : kShortcutSpecs)
        m_shortcuts.insert(QString::fromLatin1(spec.id), QString::fromLatin1(spec.defaultSequence));

    if (!profileDirectory.trimmed().isEmpty()) {
        m_settingsPath = QDir(profileDirectory.trimmed()).filePath(QStringLiteral("settings.ini"));
    } else if (!m_privateMode) {
        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (!appData.isEmpty())
            m_settingsPath = QDir(appData).filePath(QStringLiteral("settings.ini"));
    }

    loadFromDisk();
}

void BrowserSettings::loadFromDisk() {
    if (m_settingsPath.isEmpty())
        return;
    if (m_privateMode && !QFileInfo::exists(m_settingsPath))
        return;

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const QString savedEngine = settings.value(QStringLiteral("search/engine")).toString().trimmed().toLower();
    if (isValidSearchEngine(savedEngine))
        m_searchEngine = savedEngine;

    const QString savedCustom = settings.value(QStringLiteral("search/customUrl")).toString().trimmed();
    if (isValidSearchTemplate(savedCustom))
        m_customSearchUrl = savedCustom;

    const QString savedStartup = settings.value(QStringLiteral("startup/behavior")).toString().trimmed().toLower();
    if (isValidStartupBehavior(savedStartup))
        m_startupBehavior = savedStartup;

    const QString savedHomepage = settings.value(QStringLiteral("startup/homepage")).toString().trimmed();
    QString normalizedHomepage;
    if (!savedHomepage.isEmpty() && isValidHomepage(savedHomepage, &normalizedHomepage))
        m_homepage = normalizedHomepage;

    if (settings.contains(QStringLiteral("tabs/idleSuspendMinutes"))) {
        bool ok = false;
        const int mins = settings.value(QStringLiteral("tabs/idleSuspendMinutes")).toInt(&ok);
        if (ok)
            m_idleTabSuspendMinutes = std::clamp(mins, 0, 1440);
    }

    static const QRegularExpression hexColorRe(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    const QString savedColor = settings.value(QStringLiteral("appearance/profileAccentColor")).toString().trimmed();
    if (hexColorRe.match(savedColor).hasMatch())
        m_profileAccentColor = savedColor.toLower();

    QHash<QString, QString> loadedShortcuts = m_shortcuts;
    QList<QPair<QString, QString>> pendingOverrides;
    settings.beginGroup(QStringLiteral("shortcuts"));
    for (const auto &spec : kShortcutSpecs) {
        const QString action = QString::fromLatin1(spec.id);
        if (!settings.contains(action))
            continue;
        const QString normalized = normalizeShortcut(settings.value(action).toString());
        if (!normalized.isEmpty())
            pendingOverrides.append({action, normalized});
    }
    settings.endGroup();

    for (const auto &[action, sequence] : pendingOverrides)
        loadedShortcuts[action] = sequence;

    // Validate there are no conflicts among loaded shortcuts; fall back to defaults if corrupted.
    QHash<QString, QString> seenSequences;
    bool hasConflict = false;
    for (const auto &spec : kShortcutSpecs) {
        const QString action = QString::fromLatin1(spec.id);
        const QString seq = loadedShortcuts.value(action);
        if (seq.isEmpty() || seenSequences.contains(seq)) {
            hasConflict = true;
            break;
        }
        seenSequences.insert(seq, action);
    }
    if (!hasConflict)
        m_shortcuts = loadedShortcuts;

    m_hiddenSidebarItems = normalizeHiddenSidebarItems(
        settings.value(QStringLiteral("appearance/hiddenSidebarItems")).toStringList());
}

void BrowserSettings::persist() const {
    if (m_privateMode || m_settingsPath.isEmpty())
        return;
    const QFileInfo info(m_settingsPath);
    QDir().mkpath(info.absolutePath());

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("search/engine"), m_searchEngine);
    settings.setValue(QStringLiteral("search/customUrl"), m_customSearchUrl);
    settings.setValue(QStringLiteral("startup/behavior"), m_startupBehavior);
    settings.setValue(QStringLiteral("startup/homepage"), m_homepage);
    settings.setValue(QStringLiteral("tabs/idleSuspendMinutes"), m_idleTabSuspendMinutes);
    settings.setValue(QStringLiteral("appearance/profileAccentColor"), m_profileAccentColor);
    settings.setValue(QStringLiteral("appearance/hiddenSidebarItems"), m_hiddenSidebarItems);

    settings.beginGroup(QStringLiteral("shortcuts"));
    settings.remove(QString());
    for (const auto &spec : kShortcutSpecs) {
        const QString action = QString::fromLatin1(spec.id);
        settings.setValue(action, m_shortcuts.value(action));
    }
    settings.endGroup();
    settings.sync();
}

bool BrowserSettings::isValidSearchEngine(const QString &engineId) {
    if (engineId == QStringLiteral("custom"))
        return true;
    for (const auto &spec : kBuiltInEngines) {
        if (engineId == QLatin1String(spec.id))
            return true;
    }
    return false;
}

bool BrowserSettings::isValidSearchTemplate(const QString &urlTemplate) {
    const QString trimmed = urlTemplate.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 1024 || hasDisallowedUrlCharacters(trimmed))
        return false;
    if (!trimmed.contains(QStringLiteral("%s")))
        return false;
    QString sample = trimmed;
    sample.replace(QStringLiteral("%s"), QStringLiteral("waypoint"));
    const QUrl parsed(sample, QUrl::StrictMode);
    return isSafeHttpUrl(parsed);
}

bool BrowserSettings::isValidStartupBehavior(const QString &behavior) {
    return behavior == QStringLiteral("restore")
        || behavior == QStringLiteral("blank")
        || behavior == QStringLiteral("homepage");
}

bool BrowserSettings::isValidHomepage(const QString &url, QString *normalized) {
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty()) {
        if (normalized)
            normalized->clear();
        return true;
    }
    if (trimmed.size() > 2048 || hasDisallowedUrlCharacters(trimmed))
        return false;
    const QUrl parsed(trimmed, QUrl::StrictMode);
    if (!isSafeHttpUrl(parsed))
        return false;
    if (normalized)
        *normalized = parsed.toString();
    return true;
}

QString BrowserSettings::normalizeShortcut(const QString &sequence) {
    const QString trimmed = sequence.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 64)
        return {};
    if (trimmed.size() > 1 && trimmed.endsWith(QLatin1Char('+'))
        && !trimmed.endsWith(QStringLiteral("++")))
        return {};

    const QKeySequence parsed = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
    if (parsed.isEmpty() || parsed.count() != 1)
        return {};

    const QKeyCombination combo = parsed[0];
    if (combo.key() == Qt::Key_unknown || static_cast<int>(combo.key()) == 0)
        return {};

    const QString canonical = parsed.toString(QKeySequence::PortableText).trimmed();
    if (canonical.isEmpty())
        return {};
    if (QKeySequence::fromString(canonical, QKeySequence::PortableText) != parsed)
        return {};
    return canonical;
}

QString BrowserSettings::searchEngine() const {
    return m_searchEngine;
}

void BrowserSettings::setSearchEngine(const QString &engineId) {
    const QString normalized = engineId.trimmed().toLower();
    if (!isValidSearchEngine(normalized) || normalized == m_searchEngine)
        return;
    m_searchEngine = normalized;
    persist();
    emit changed();
}

QString BrowserSettings::customSearchUrl() const {
    return m_customSearchUrl;
}

void BrowserSettings::setCustomSearchUrl(const QString &urlTemplate) {
    const QString trimmed = urlTemplate.trimmed();
    if (trimmed.isEmpty()) {
        const bool hadChange = !m_customSearchUrl.isEmpty() || !m_customSearchUrlError.isEmpty();
        m_customSearchUrl.clear();
        m_customSearchUrlError.clear();
        if (hadChange) {
            persist();
            emit changed();
        }
        return;
    }
    if (!isValidSearchTemplate(trimmed)) {
        m_customSearchUrlError = tr("Enter an http:// or https:// search URL containing %s.");
        emit changed();
        return;
    }
    const bool hadChange = (m_customSearchUrl != trimmed) || !m_customSearchUrlError.isEmpty();
    m_customSearchUrl = trimmed;
    m_customSearchUrlError.clear();
    if (hadChange) {
        persist();
        emit changed();
    }
}

QString BrowserSettings::customSearchUrlError() const {
    return m_customSearchUrlError;
}

QVariantList BrowserSettings::searchEngines() const {
    QVariantList list;
    for (const auto &spec : kBuiltInEngines) {
        list.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(spec.id)},
            {QStringLiteral("label"), QString::fromLatin1(spec.label)},
            {QStringLiteral("template"), QString::fromLatin1(spec.urlTemplate)},
        });
    }
    list.append(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("custom")},
        {QStringLiteral("label"), tr("Custom")},
        {QStringLiteral("template"), QString()},
    });
    return list;
}

QUrl BrowserSettings::searchUrl(const QString &query) const {
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty())
        return {};

    QString activeTemplate;
    if (m_searchEngine == QStringLiteral("custom") && isValidSearchTemplate(m_customSearchUrl))
        activeTemplate = m_customSearchUrl;
    else
        activeTemplate = builtInTemplateFor(m_searchEngine);

    const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(trimmed));
    QString composed = activeTemplate;
    composed.replace(QStringLiteral("%s"), encoded);
    const QUrl url(composed, QUrl::StrictMode);
    return isSafeHttpUrl(url) ? url : QUrl();
}

QString BrowserSettings::startupBehavior() const {
    return m_startupBehavior;
}

void BrowserSettings::setStartupBehavior(const QString &behavior) {
    const QString normalized = behavior.trimmed().toLower();
    if (!isValidStartupBehavior(normalized) || normalized == m_startupBehavior)
        return;
    m_startupBehavior = normalized;
    persist();
    emit changed();
}

QString BrowserSettings::homepage() const {
    return m_homepage;
}

void BrowserSettings::setHomepage(const QString &url) {
    QString normalized;
    if (!isValidHomepage(url, &normalized)) {
        m_homepageError = tr("Enter a valid http:// or https:// homepage URL.");
        emit changed();
        return;
    }
    const bool hadChange = (m_homepage != normalized) || !m_homepageError.isEmpty();
    m_homepage = normalized;
    m_homepageError.clear();
    if (hadChange) {
        persist();
        emit changed();
    }
}

QString BrowserSettings::homepageError() const {
    return m_homepageError;
}

QVariantMap BrowserSettings::shortcuts() const {
    QVariantMap map;
    for (const auto &spec : kShortcutSpecs) {
        const QString action = QString::fromLatin1(spec.id);
        map.insert(action, m_shortcuts.value(action));
    }
    return map;
}

QVariantList BrowserSettings::shortcutEntries() const {
    QVariantList entries;
    for (const auto &spec : kShortcutSpecs) {
        const QString action = QString::fromLatin1(spec.id);
        entries.append(QVariantMap{
            {QStringLiteral("id"), action},
            {QStringLiteral("label"), shortcutLabel(action)},
            {QStringLiteral("sequence"), m_shortcuts.value(action)},
            {QStringLiteral("defaultSequence"), QString::fromLatin1(spec.defaultSequence)},
        });
    }
    return entries;
}

QString BrowserSettings::shortcut(const QString &action) const {
    return m_shortcuts.value(action);
}

bool BrowserSettings::setShortcut(const QString &action, const QString &sequence) {
    if (!m_shortcuts.contains(action)) {
        m_shortcutError = tr("Unknown shortcut action.");
        emit changed();
        return false;
    }
    const QString canonical = normalizeShortcut(sequence);
    if (canonical.isEmpty()) {
        m_shortcutError = tr("Enter a valid keyboard shortcut.");
        emit changed();
        return false;
    }

    const QKeySequence candidate = QKeySequence::fromString(canonical, QKeySequence::PortableText);
    for (const auto &spec : kShortcutSpecs) {
        const QString otherAction = QString::fromLatin1(spec.id);
        if (otherAction == action)
            continue;
        const QKeySequence existing = QKeySequence::fromString(m_shortcuts.value(otherAction), QKeySequence::PortableText);
        if (existing == candidate) {
            m_shortcutError = tr("Shortcut %1 is already assigned to %2.").arg(canonical, shortcutLabel(otherAction));
            emit changed();
            return false;
        }
    }

    m_shortcuts[action] = canonical;
    m_shortcutError.clear();
    persist();
    emit changed();
    return true;
}

void BrowserSettings::resetShortcuts() {
    for (const auto &spec : kShortcutSpecs) {
        const QString action = QString::fromLatin1(spec.id);
        m_shortcuts[action] = defaultShortcutFor(action);
    }
    m_shortcutError.clear();
    persist();
    emit changed();
}

int BrowserSettings::idleTabSuspendMinutes() const {
    return m_idleTabSuspendMinutes;
}

void BrowserSettings::setIdleTabSuspendMinutes(int minutes) {
    const int clamped = std::clamp(minutes, 0, 1440);
    if (m_idleTabSuspendMinutes == clamped)
        return;
    m_idleTabSuspendMinutes = clamped;
    persist();
    emit changed();
}

QString BrowserSettings::profileAccentColor() const {
    return m_profileAccentColor;
}

void BrowserSettings::setProfileAccentColor(const QString &hexColor) {
    const QString trimmed = hexColor.trimmed();
    static const QRegularExpression hexRe(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    QString normalized;
    if (!trimmed.isEmpty()) {
        if (!hexRe.match(trimmed).hasMatch())
            return;
        normalized = trimmed.toLower();
    }
    if (m_profileAccentColor == normalized)
        return;
    m_profileAccentColor = normalized;
    persist();
    emit changed();
}

void BrowserSettings::reset() {
    m_searchEngine = QStringLiteral("duckduckgo");
    m_customSearchUrl.clear();
    m_customSearchUrlError.clear();
    m_startupBehavior = QStringLiteral("restore");
    m_homepage.clear();
    m_homepageError.clear();
    m_idleTabSuspendMinutes = 30;
    m_profileAccentColor.clear();
    for (const auto &spec : kShortcutSpecs) {
        const QString action = QString::fromLatin1(spec.id);
        m_shortcuts[action] = defaultShortcutFor(action);
    }
    m_shortcutError.clear();
    m_hiddenSidebarItems.clear();
    emit changed();
}

QStringList BrowserSettings::normalizeHiddenSidebarItems(const QStringList &items) {
    static const QStringList kAllowed = {
        QStringLiteral("routines"),
        QStringLiteral("skills"),
        QStringLiteral("meetings"),
        QStringLiteral("chats"),
    };
    QStringList normalized;
    for (const QString &raw : items) {
        const QString id = raw.trimmed().toLower();
        if (kAllowed.contains(id) && !normalized.contains(id))
            normalized.append(id);
    }
    return normalized;
}

QStringList BrowserSettings::hiddenSidebarItems() const {
    return m_hiddenSidebarItems;
}

void BrowserSettings::setHiddenSidebarItems(const QStringList &items) {
    const QStringList normalized = normalizeHiddenSidebarItems(items);
    if (normalized == m_hiddenSidebarItems)
        return;
    m_hiddenSidebarItems = normalized;
    persist();
    emit changed();
}

bool BrowserSettings::isSidebarItemHidden(const QString &itemId) const {
    return m_hiddenSidebarItems.contains(itemId.trimmed().toLower());
}

void BrowserSettings::setSidebarItemHidden(const QString &itemId, bool hidden) {
    const QString id = itemId.trimmed().toLower();
    if (normalizeHiddenSidebarItems({id}).isEmpty())
        return;
    QStringList updated = m_hiddenSidebarItems;
    if (hidden) {
        if (!updated.contains(id))
            updated.append(id);
    } else {
        updated.removeAll(id);
    }
    setHiddenSidebarItems(updated);
}

QString BrowserSettings::shortcutError() const {
    return m_shortcutError;
}

QVariantList BrowserSettings::searchSettings(const QString &query) const {
    const QList<SettingsCatalogEntry> catalog = {
        {
            QStringLiteral("startup"),
            tr("Startup & homepage"),
            tr("Choose whether Waypoint restores tabs, opens a blank page, or loads your homepage."),
            tr("General"),
            QStringLiteral("waypoint://settings"),
            {QStringLiteral("general"), QStringLiteral("startup"), QStringLiteral("homepage"),
             QStringLiteral("restore"), QStringLiteral("session"), QStringLiteral("blank"), QStringLiteral("launch")},
        },
        {
            QStringLiteral("tab-lifecycle"),
            tr("Idle tab suspension"),
            tr("Pause inactive background tabs to save memory while keeping pinned, active, and audio tabs awake."),
            tr("General"),
            QStringLiteral("waypoint://settings"),
            {QStringLiteral("tabs"), QStringLiteral("suspend"), QStringLiteral("sleep"),
             QStringLiteral("freeze"), QStringLiteral("memory"), QStringLiteral("idle"), QStringLiteral("performance")},
        },
        {
            QStringLiteral("default-browser"),
            tr("Default browser"),
#ifdef Q_OS_MACOS
            tr("To set Waypoint as your default browser on macOS, open System Settings → Desktop & Dock → Default web browser."),
#else
            tr("Check whether Waypoint is registered as the system default web browser on Linux."),
#endif
            tr("General"),
            QStringLiteral("waypoint://settings"),
            {QStringLiteral("default"), QStringLiteral("browser"), QStringLiteral("xdg"),
             QStringLiteral("desktop"), QStringLiteral("links"), QStringLiteral("http"), QStringLiteral("https")},
        },
        {
            QStringLiteral("search-engine"),
            tr("Search engine"),
            tr("Choose the default web search provider or set a custom search URL template."),
            tr("Search"),
            QStringLiteral("waypoint://settings"),
            {QStringLiteral("search"), QStringLiteral("engine"), QStringLiteral("duckduckgo"),
             QStringLiteral("google"), QStringLiteral("kagi"), QStringLiteral("bing"),
             QStringLiteral("startpage"), QStringLiteral("custom"), QStringLiteral("address bar")},
        },
        {
            QStringLiteral("shortcuts"),
            tr("Keyboard shortcuts"),
            tr("Customize browser, tab, companion, and library keyboard shortcuts."),
            tr("Shortcuts"),
            QStringLiteral("waypoint://settings"),
            {QStringLiteral("shortcuts"), QStringLiteral("keyboard"), QStringLiteral("keybindings"),
             QStringLiteral("hotkeys"), QStringLiteral("keys"), QStringLiteral("ctrl")},
        },
        {
            QStringLiteral("browser-import"),
            tr("Import browser data"),
            tr("Import bookmarks and browsing history from Chrome, Chromium, Brave, Vivaldi, Edge, Firefox, or HTML and JSON files."),
            tr("Import"),
            QStringLiteral("waypoint://settings/import"),
            {QStringLiteral("import"), QStringLiteral("bookmarks"), QStringLiteral("history"),
             QStringLiteral("chrome"), QStringLiteral("chromium"), QStringLiteral("brave"),
             QStringLiteral("vivaldi"), QStringLiteral("edge"), QStringLiteral("firefox"),
             QStringLiteral("html"), QStringLiteral("json"), QStringLiteral("migrate")},
        },
        {
            QStringLiteral("downloads"),
            tr("Downloads"),
            tr("Choose the default download folder and whether to ask before saving each file."),
            tr("Downloads"),
            QStringLiteral("waypoint://settings/downloads"),
            {QStringLiteral("downloads"), QStringLiteral("folder"), QStringLiteral("save"),
             QStringLiteral("files"), QStringLiteral("location"), QStringLiteral("directory")},
        },
        {
            QStringLiteral("privacy"),
            tr("Privacy & content blocking"),
            tr("Manage tracker and ad blocking, allowlisted sites, clear browsing data, and export support logs."),
            tr("Privacy"),
            QStringLiteral("waypoint://settings/privacy"),
            {QStringLiteral("privacy"), QStringLiteral("blocker"), QStringLiteral("adblock"),
             QStringLiteral("trackers"), QStringLiteral("ads"), QStringLiteral("cookies"),
             QStringLiteral("cache"), QStringLiteral("clear"), QStringLiteral("support log"),
             QStringLiteral("cosmetic"), QStringLiteral("filters")},
        },
        {
            QStringLiteral("site-permissions"),
            tr("Site permissions"),
            tr("Review and clear saved camera, microphone, location, clipboard, and notification decisions."),
            tr("Privacy"),
            QStringLiteral("waypoint://settings/site-permissions"),
            {QStringLiteral("site"), QStringLiteral("permissions"), QStringLiteral("camera"),
             QStringLiteral("microphone"), QStringLiteral("location"), QStringLiteral("notifications"),
             QStringLiteral("clipboard"), QStringLiteral("allow"), QStringLiteral("block")},
        },
        {
            QStringLiteral("ai-permissions"),
            tr("AI browser permissions"),
            tr("Control which browser actions the companion and delegated workers may perform automatically."),
            tr("Companion"),
            QStringLiteral("waypoint://settings/ai-permissions"),
            {QStringLiteral("ai"), QStringLiteral("companion"), QStringLiteral("permissions"),
             QStringLiteral("autonomy"), QStringLiteral("workers"), QStringLiteral("delegate"),
             QStringLiteral("operate"), QStringLiteral("click"), QStringLiteral("type")},
        },
        {
            QStringLiteral("providers"),
            tr("Switch AI provider"),
            tr("Choose your AI provider"),
            tr("Companion"),
            QStringLiteral("waypoint://settings/providers"),
            {QStringLiteral("switch"), QStringLiteral("change"), QStringLiteral("provider"),
             QStringLiteral("codex"), QStringLiteral("claude"), QStringLiteral("gemini"),
             QStringLiteral("antigravity"), QStringLiteral("agy"), QStringLiteral("cli")},
        },
        {
            QStringLiteral("models"),
            tr("AI providers & models"),
            tr("Choose your active CLI provider (OpenAI Codex, Claude Code, Gemini CLI, or Antigravity CLI), default model, and reasoning effort."),
            tr("Companion"),
            QStringLiteral("waypoint://settings/models"),
            {QStringLiteral("models"), QStringLiteral("model"), QStringLiteral("effort"),
             QStringLiteral("reasoning"), QStringLiteral("codex"), QStringLiteral("claude"),
             QStringLiteral("gemini"), QStringLiteral("antigravity"), QStringLiteral("agy"),
             QStringLiteral("openai"), QStringLiteral("anthropic"),
             QStringLiteral("google"), QStringLiteral("provider"), QStringLiteral("providers"),
             QStringLiteral("cli"), QStringLiteral("ai")},
        },
        {
            QStringLiteral("memory"),
            tr("Saved memory"),
            tr("Edit facts and preferences remembered across the profile or for a specific companion."),
            tr("Companion"),
            QStringLiteral("waypoint://settings/memory"),
            {QStringLiteral("memory"), QStringLiteral("remember"), QStringLiteral("facts"),
             QStringLiteral("preferences"), QStringLiteral("companion"), QStringLiteral("profile")},
        },
        {
            QStringLiteral("skills"),
            tr("Skills & workflows"),
            tr("Create and edit reusable prompts and workflows for your companions."),
            tr("Companion"),
            QStringLiteral("waypoint://skills"),
            {QStringLiteral("skills"), QStringLiteral("workflows"), QStringLiteral("prompts"),
             QStringLiteral("templates"), QStringLiteral("reusable")},
        },
        {
            QStringLiteral("usage"),
            tr("Token usage"),
            tr("Inspect input, cached, and output token counts and model calls by category."),
            tr("Companion"),
            QStringLiteral("waypoint://settings/usage"),
            {QStringLiteral("usage"), QStringLiteral("tokens"), QStringLiteral("codex"),
             QStringLiteral("claude"), QStringLiteral("gemini"), QStringLiteral("antigravity"), QStringLiteral("agy"),
             QStringLiteral("calls"), QStringLiteral("stats"), QStringLiteral("input"), QStringLiteral("output")},
        },
        {
            QStringLiteral("mcp"),
            tr("MCP integrations"),
            tr("Connect opt-in remote HTTP MCP servers and control per-tool permissions."),
            tr("Companion"),
            QStringLiteral("waypoint://settings/mcp"),
            {QStringLiteral("mcp"), QStringLiteral("tools"), QStringLiteral("integrations"),
             QStringLiteral("servers"), QStringLiteral("jsonrpc"), QStringLiteral("api")},
        },
        {
            QStringLiteral("projects"),
            tr("Workspace projects"),
            tr("Organize links, chats, and notes into dedicated workflow projects."),
            tr("General"),
            QStringLiteral("waypoint://projects"),
            {QStringLiteral("projects"), QStringLiteral("collections"), QStringLiteral("workspace"),
             QStringLiteral("folders"), QStringLiteral("organize")},
        },
        {
            QStringLiteral("extensions"),
            tr("Extensions"),
            tr("Load unpacked Chromium extensions and inspect their requested permissions."),
            tr("General"),
            QStringLiteral("waypoint://settings/extensions"),
            {QStringLiteral("extensions"), QStringLiteral("addons"), QStringLiteral("plugins"),
             QStringLiteral("manifest"), QStringLiteral("chrome"), QStringLiteral("unpacked")},
        },
    };

    const auto toVariant = [](const SettingsCatalogEntry &entry) {
        return QVariantMap{
            {QStringLiteral("id"), entry.id},
            {QStringLiteral("title"), entry.title},
            {QStringLiteral("description"), entry.description},
            {QStringLiteral("section"), entry.section},
            {QStringLiteral("route"), entry.route},
            {QStringLiteral("keywords"), entry.keywords},
        };
    };

    const QString trimmed = query.trimmed().toLower();
    if (trimmed.isEmpty()) {
        QVariantList all;
        for (const auto &entry : catalog)
            all.append(toVariant(entry));
        return all;
    }

    const QStringList terms = trimmed.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<QPair<int, SettingsCatalogEntry>> ranked;

    for (const auto &entry : catalog) {
        const QString titleLower = entry.title.toLower();
        const QString sectionLower = entry.section.toLower();
        const QString descLower = entry.description.toLower();
        const QString idLower = entry.id.toLower();

        int score = 0;
        if (titleLower == trimmed || idLower == trimmed)
            score += 120;
        else if (titleLower.startsWith(trimmed))
            score += 80;
        else if (titleLower.contains(trimmed))
            score += 55;

        if (sectionLower == trimmed)
            score += 45;
        else if (sectionLower.contains(trimmed))
            score += 25;

        for (const QString &kw : entry.keywords) {
            if (kw == trimmed)
                score += 50;
            else if (kw.startsWith(trimmed))
                score += 30;
            else if (kw.contains(trimmed))
                score += 15;
        }

        if (descLower.contains(trimmed))
            score += 12;

        bool allTermsMatch = true;
        int termScore = 0;
        for (const QString &term : terms) {
            int matchForTerm = 0;
            if (titleLower.contains(term))
                matchForTerm += 24;
            if (idLower.contains(term))
                matchForTerm += 18;
            if (sectionLower.contains(term))
                matchForTerm += 14;
            for (const QString &kw : entry.keywords) {
                if (kw == term) {
                    matchForTerm += 20;
                    break;
                }
                if (kw.contains(term)) {
                    matchForTerm += 10;
                    break;
                }
            }
            if (descLower.contains(term))
                matchForTerm += 6;
            if (matchForTerm == 0) {
                allTermsMatch = false;
                break;
            }
            termScore += matchForTerm;
        }

        if (allTermsMatch) {
            score += termScore;
            if (score > 0)
                ranked.append({score, entry});
        }
    }

    std::stable_sort(ranked.begin(), ranked.end(), [](const auto &left, const auto &right) {
        return left.first > right.first;
    });

    QVariantList result;
    for (const auto &item : ranked)
        result.append(toVariant(item.second));
    return result;
}

bool BrowserSettings::privateMode() const {
    return m_privateMode;
}

QVariantMap BrowserSettings::defaultBrowserStatus() const {
#ifdef Q_OS_MACOS
    return {{"supported", false}, {"isDefault", false}, {"current", QString()},
            {"error", tr("To set Waypoint as your default browser on macOS, open System Settings → Desktop & Dock → Default web browser.")}};
#else
    const QString xdg = QStandardPaths::findExecutable(QStringLiteral("xdg-settings"));
    if (xdg.isEmpty()) {
        return {
            {QStringLiteral("supported"), false},
            {QStringLiteral("isDefault"), false},
            {QStringLiteral("current"), QString()},
            {QStringLiteral("error"), tr("xdg-settings is not available on this system.")}
        };
    }

    QProcess proc;
    proc.start(xdg, {QStringLiteral("get"), QStringLiteral("default-web-browser")});
    if (!proc.waitForFinished(2500)) {
        proc.kill();
        proc.waitForFinished(500);
        return {
            {QStringLiteral("supported"), true},
            {QStringLiteral("isDefault"), false},
            {QStringLiteral("current"), QString()},
            {QStringLiteral("error"), tr("Timed out checking the default browser.")}
        };
    }

    const QString current = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    const bool ok = proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
    const bool isDefault = ok && current.compare(QStringLiteral("waypoint.desktop"), Qt::CaseInsensitive) == 0;
    return {
        {QStringLiteral("supported"), true},
        {QStringLiteral("isDefault"), isDefault},
        {QStringLiteral("current"), ok ? current : QString()},
        {QStringLiteral("error"), ok ? QString() : QString::fromUtf8(proc.readAllStandardError()).trimmed()}
    };
#endif
}

QVariantMap BrowserSettings::setAsDefaultBrowser() const {
#ifdef Q_OS_MACOS
    return {{"ok", false}, {"isDefault", false}, {"message", defaultBrowserStatus().value("error")}};
#else
    if (m_privateMode) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("isDefault"), false},
            {QStringLiteral("message"), tr("Default browser cannot be changed from a private window.")}
        };
    }
    const QString xdg = QStandardPaths::findExecutable(QStringLiteral("xdg-settings"));
    if (xdg.isEmpty()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("isDefault"), false},
            {QStringLiteral("message"), tr("xdg-settings is not available on this system.")}
        };
    }

    QProcess proc;
    proc.start(xdg, {QStringLiteral("set"), QStringLiteral("default-web-browser"), QStringLiteral("waypoint.desktop")});
    if (!proc.waitForFinished(3000)) {
        proc.kill();
        proc.waitForFinished(500);
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("isDefault"), false},
            {QStringLiteral("message"), tr("Timed out updating the default browser.")}
        };
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("isDefault"), false},
            {QStringLiteral("message"), err.isEmpty() ? tr("Could not register Waypoint as the default browser.") : err}
        };
    }

    const QVariantMap status = defaultBrowserStatus();
    const bool isDefault = status.value(QStringLiteral("isDefault")).toBool();
    return {
        {QStringLiteral("ok"), isDefault},
        {QStringLiteral("isDefault"), isDefault},
        {QStringLiteral("current"), status.value(QStringLiteral("current")).toString()},
        {QStringLiteral("message"), isDefault
            ? tr("Waypoint is now your default web browser.")
            : tr("Desktop settings did not confirm Waypoint as default.")}
    };
#endif
}
