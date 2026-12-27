#include "extensionregistry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QQuickWebEngineProfile>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>

#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0) && __has_include(<QWebEngineExtensionManager>) && __has_include(<QWebEngineExtensionInfo>)
#include <QWebEngineExtensionInfo>
#include <QWebEngineExtensionManager>
#define WAYPOINT_HAS_WEBENGINE_EXTENSIONS 1
#else
#define WAYPOINT_HAS_WEBENGINE_EXTENSIONS 0
#endif

namespace {
constexpr int kMaxExtensions = 32;
constexpr qint64 kMaxManifestBytes = 131072;
constexpr int kMaxCommands = 20;

QStringList stringListFromJson(const QJsonArray &arr, int limit = 40) {
    QStringList out;
    for (const QJsonValue &val : arr) {
        const QString s = val.toString().trimmed().left(160);
        if (!s.isEmpty() && !out.contains(s))
            out.append(s);
        if (out.size() >= limit)
            break;
    }
    return out;
}

QString normalizeExtensionRelativePath(const QString &rawPath) {
    QString path = rawPath.trimmed();
    if (path.isEmpty() || path.size() > 240)
        return {};
    for (const QChar ch : path) {
        if (ch.category() == QChar::Other_Control)
            return {};
    }
    if (path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char(':')))
        return {};
    if (path.startsWith(QLatin1Char('/')))
        return {};

    // Strip optional query/fragment only if present? Manifest paths shouldn't escape, keep clean segments.
    const qsizetype qIdx = path.indexOf(QLatin1Char('?'));
    if (qIdx >= 0)
        path = path.left(qIdx);
    const qsizetype hIdx = path.indexOf(QLatin1Char('#'));
    if (hIdx >= 0)
        path = path.left(hIdx);

    const QStringList rawSegments = path.split(QLatin1Char('/'));
    QStringList cleanSegments;
    for (const QString &seg : rawSegments) {
        if (seg.isEmpty() || seg == QStringLiteral("."))
            continue;
        if (seg == QStringLiteral(".."))
            return {};
        cleanSegments.append(seg);
    }
    if (cleanSegments.isEmpty())
        return {};
    return cleanSegments.join(QLatin1Char('/'));
}

QVariantList extractCommands(const QJsonObject &commandsObj) {
    QVariantList out;
    QStringList keys = commandsObj.keys();
    keys.sort();
    for (const QString &key : keys) {
        if (out.size() >= kMaxCommands)
            break;
        const QJsonValue val = commandsObj.value(key);
        if (!val.isObject())
            continue;
        const QJsonObject cmdObj = val.toObject();
        QString shortcut;
        const QJsonValue skVal = cmdObj.value(QStringLiteral("suggested_key"));
        if (skVal.isString()) {
            shortcut = skVal.toString().simplified().left(60);
        } else if (skVal.isObject()) {
            const QJsonObject skObj = skVal.toObject();
            shortcut = skObj.value(QStringLiteral("default")).toString().simplified();
            if (shortcut.isEmpty())
                shortcut = skObj.value(QStringLiteral("mac")).toString().simplified();
            if (shortcut.isEmpty())
                shortcut = skObj.value(QStringLiteral("linux")).toString().simplified();
            if (shortcut.isEmpty())
                shortcut = skObj.value(QStringLiteral("windows")).toString().simplified();
            shortcut = shortcut.left(60);
        }
        const QString description = cmdObj.value(QStringLiteral("description")).toString().simplified().left(160);
        out.append(QVariantMap{
            {QStringLiteral("name"), key.simplified().left(80)},
            {QStringLiteral("shortcut"), shortcut},
            {QStringLiteral("description"), description},
        });
    }
    return out;
}

bool isValidWebEngineId(const QString &id) {
    if (id.isEmpty() || id.size() > 128)
        return false;
    for (const QChar ch : id) {
        if (!ch.isLetterOrNumber() && ch != QLatin1Char('-') && ch != QLatin1Char('_'))
            return false;
    }
    return true;
}
} // namespace

ExtensionRegistry::ExtensionRegistry(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent), m_privateMode(privateMode) {
    if (!profileDirectory.trimmed().isEmpty()) {
        m_settingsPath = QDir(profileDirectory.trimmed()).filePath(QStringLiteral("extensions.ini"));
    } else if (!m_privateMode) {
        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (!appData.isEmpty())
            m_settingsPath = QDir(appData).filePath(QStringLiteral("extensions.ini"));
    }
    loadFromDisk();
}

bool ExtensionRegistry::nativeLoaderSupported() const {
#if WAYPOINT_HAS_WEBENGINE_EXTENSIONS
    return true;
#else
    return false;
#endif
}

int ExtensionRegistry::pendingEngineOperations() const {
    int pending = m_pendingUnloads;
    for (const ExtensionRecord &rec : m_extensions) {
        if (rec.loadRequested)
            ++pending;
    }
    return pending;
}

void ExtensionRegistry::attachProfile(QObject *profileObject) {
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(profileObject);
    if (!profile || m_profile == profile)
        return;
    if (m_connectedManager) {
        disconnect(m_connectedManager, nullptr, this, nullptr);
        m_connectedManager = nullptr;
    }
    m_profile = profile;
#if WAYPOINT_HAS_WEBENGINE_EXTENSIONS
    if (!m_privateMode && !m_profile->isOffTheRecord()) {
        if (auto *mgr = m_profile->extensionManager(); mgr && m_connectedManager != mgr) {
            m_connectedManager = mgr;
            connect(mgr, &QWebEngineExtensionManager::loadFinished, this,
                    [this, mgr](const QWebEngineExtensionInfo &info) {
                if (m_connectedManager != mgr)
                    return;
                const QString infoCanonical = QFileInfo(info.path()).canonicalFilePath();
                bool updated = false;
                for (ExtensionRecord &rec : m_extensions) {
                    const bool matched = (!infoCanonical.isEmpty() && infoCanonical == rec.path)
                        || info.path() == rec.path
                        || (!info.name().isEmpty() && info.name() == rec.name);
                    if (!matched)
                        continue;
                    rec.loadRequested = false;
                    const QString err = info.error().trimmed();
                    if (info.isLoaded() && err.isEmpty()) {
                        rec.loadedInEngine = true;
                        rec.webEngineId = info.id().trimmed();
                        if (info.isEnabled() != rec.enabled)
                            mgr->setExtensionEnabled(info, rec.enabled);
                        rec.engineStatus = rec.enabled ? tr("Loaded in WebEngine") : tr("Disabled");
                    } else {
                        rec.loadedInEngine = false;
                        rec.webEngineId.clear();
                        rec.engineStatus = err.isEmpty()
                            ? tr("WebEngine failed to load extension")
                            : tr("Load failed: %1").arg(err);
                        m_lastError = rec.engineStatus;
                    }
                    updated = true;
                    break;
                }
                if (updated)
                    emit changed();
            });
            connect(mgr, &QWebEngineExtensionManager::unloadFinished, this,
                    [this, mgr](const QWebEngineExtensionInfo &info) {
                if (m_connectedManager != mgr)
                    return;
                if (m_pendingUnloads > 0)
                    --m_pendingUnloads;
                const QString infoCanonical = QFileInfo(info.path()).canonicalFilePath();
                bool updated = false;
                for (ExtensionRecord &rec : m_extensions) {
                    const bool matched = (!infoCanonical.isEmpty() && infoCanonical == rec.path)
                        || info.path() == rec.path
                        || (!info.name().isEmpty() && info.name() == rec.name);
                    if (!matched)
                        continue;
                    rec.loadRequested = false;
                    rec.loadedInEngine = false;
                    rec.webEngineId.clear();
                    rec.engineStatus = rec.enabled ? tr("Unloaded from WebEngine") : tr("Disabled");
                    updated = true;
                    break;
                }
                if (updated || m_pendingUnloads == 0)
                    emit changed();
            });
        }
    }
#endif
    syncToEngine();
}

QVariantMap ExtensionRegistry::inspectManifest(const QString &directoryPath) const {
    const QString trimmed = directoryPath.trimmed();
    if (trimmed.isEmpty())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Choose an unpacked extension folder.")}};

    const QFileInfo dirInfo(trimmed);
    if (!dirInfo.exists() || !dirInfo.isDir() || dirInfo.isSymLink())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("The extension path must be an existing directory.")}};

    const QString canonicalDir = dirInfo.canonicalFilePath();
    if (canonicalDir.isEmpty())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Could not resolve the extension folder path.")}};

    const QString manifestPath = QDir(canonicalDir).filePath(QStringLiteral("manifest.json"));
    const QFileInfo manifestInfo(manifestPath);
    if (!manifestInfo.exists() || !manifestInfo.isFile() || manifestInfo.isSymLink())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("No manifest.json file was found in that folder.")}};
    if (manifestInfo.size() <= 0 || manifestInfo.size() > kMaxManifestBytes)
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("manifest.json is empty or exceeds the size limit.")}};
    if (!manifestInfo.canonicalFilePath().startsWith(canonicalDir + QLatin1Char('/')))
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("manifest.json must reside inside the selected folder.")}};

    QFile file(manifestPath);
    if (!file.open(QIODevice::ReadOnly))
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("Could not read manifest.json.")}};

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.read(kMaxManifestBytes), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("manifest.json is not valid JSON.")}};

    const QJsonObject obj = doc.object();
    const QString name = obj.value(QStringLiteral("name")).toString().simplified().left(100);
    const QString version = obj.value(QStringLiteral("version")).toString().simplified().left(40);
    const int mv = obj.value(QStringLiteral("manifest_version")).toInt();
    if (name.isEmpty() || version.isEmpty() || (mv != 2 && mv != 3))
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), tr("manifest.json must include name, version, and manifest_version 2 or 3.")}};

    const QString desc = obj.value(QStringLiteral("description")).toString().simplified().left(300);
    const QStringList perms = stringListFromJson(obj.value(QStringLiteral("permissions")).toArray());
    const QStringList hosts = stringListFromJson(obj.value(QStringLiteral("host_permissions")).toArray());

    QString rawPopup = obj.value(QStringLiteral("action")).toObject().value(QStringLiteral("default_popup")).toString();
    if (rawPopup.trimmed().isEmpty())
        rawPopup = obj.value(QStringLiteral("browser_action")).toObject().value(QStringLiteral("default_popup")).toString();
    if (rawPopup.trimmed().isEmpty())
        rawPopup = obj.value(QStringLiteral("page_action")).toObject().value(QStringLiteral("default_popup")).toString();
    const QString popupPath = normalizeExtensionRelativePath(rawPopup);

    const QString sidePanelPath = normalizeExtensionRelativePath(
        obj.value(QStringLiteral("side_panel")).toObject().value(QStringLiteral("default_path")).toString());

    QString rawOptions = obj.value(QStringLiteral("options_ui")).toObject().value(QStringLiteral("page")).toString();
    if (rawOptions.trimmed().isEmpty())
        rawOptions = obj.value(QStringLiteral("options_page")).toString();
    const QString optionsPath = normalizeExtensionRelativePath(rawOptions);

    const QVariantList commands = extractCommands(obj.value(QStringLiteral("commands")).toObject());

    return {
        {QStringLiteral("ok"), true},
        {QStringLiteral("name"), name},
        {QStringLiteral("version"), version},
        {QStringLiteral("description"), desc},
        {QStringLiteral("manifestVersion"), mv},
        {QStringLiteral("path"), canonicalDir},
        {QStringLiteral("permissions"), perms},
        {QStringLiteral("hostPermissions"), hosts},
        {QStringLiteral("actionPopup"), popupPath},
        {QStringLiteral("popupPath"), popupPath},
        {QStringLiteral("sidePanelPath"), sidePanelPath},
        {QStringLiteral("optionsPath"), optionsPath},
        {QStringLiteral("commands"), commands}
    };
}

void ExtensionRegistry::loadFromDisk() {
    m_extensions.clear();
    if (m_privateMode || m_settingsPath.isEmpty() || !QFileInfo::exists(m_settingsPath))
        return;

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const int count = settings.beginReadArray(QStringLiteral("extensions"));
    for (int i = 0; i < count && m_extensions.size() < kMaxExtensions; ++i) {
        settings.setArrayIndex(i);
        const QString id = settings.value(QStringLiteral("id")).toString().trimmed();
        const QString path = settings.value(QStringLiteral("path")).toString().trimmed();
        if (id.isEmpty() || path.isEmpty())
            continue;
        const QVariantMap info = inspectManifest(path);
        ExtensionRecord rec;
        rec.id = id;
        rec.path = path;
        rec.enabled = settings.value(QStringLiteral("enabled"), true).toBool();
        if (info.value(QStringLiteral("ok")).toBool()) {
            rec.name = info.value(QStringLiteral("name")).toString();
            rec.version = info.value(QStringLiteral("version")).toString();
            rec.description = info.value(QStringLiteral("description")).toString();
            rec.manifestVersion = info.value(QStringLiteral("manifestVersion")).toInt();
            rec.permissions = info.value(QStringLiteral("permissions")).toStringList();
            rec.hostPermissions = info.value(QStringLiteral("hostPermissions")).toStringList();
            rec.actionPopup = info.value(QStringLiteral("actionPopup")).toString();
            rec.popupPath = info.value(QStringLiteral("popupPath")).toString();
            rec.sidePanelPath = info.value(QStringLiteral("sidePanelPath")).toString();
            rec.optionsPath = info.value(QStringLiteral("optionsPath")).toString();
            rec.commands = info.value(QStringLiteral("commands")).toList();
        } else {
            rec.name = settings.value(QStringLiteral("name")).toString().simplified();
            rec.version = settings.value(QStringLiteral("version")).toString();
            rec.popupPath = normalizeExtensionRelativePath(settings.value(QStringLiteral("popupPath")).toString());
            rec.actionPopup = rec.popupPath;
            rec.sidePanelPath = normalizeExtensionRelativePath(settings.value(QStringLiteral("sidePanelPath")).toString());
            rec.optionsPath = normalizeExtensionRelativePath(settings.value(QStringLiteral("optionsPath")).toString());
            rec.engineStatus = info.value(QStringLiteral("error")).toString();
        }
        if (!rec.name.isEmpty())
            m_extensions.append(rec);
    }
    settings.endArray();
}

void ExtensionRegistry::persist() const {
    if (m_privateMode || m_settingsPath.isEmpty())
        return;
    const QFileInfo info(m_settingsPath);
    QDir().mkpath(info.absolutePath());

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    settings.remove(QStringLiteral("extensions"));
    settings.beginWriteArray(QStringLiteral("extensions"), static_cast<int>(m_extensions.size()));
    for (int i = 0; i < m_extensions.size(); ++i) {
        settings.setArrayIndex(i);
        const ExtensionRecord &rec = m_extensions.at(i);
        settings.setValue(QStringLiteral("id"), rec.id);
        settings.setValue(QStringLiteral("name"), rec.name);
        settings.setValue(QStringLiteral("version"), rec.version);
        settings.setValue(QStringLiteral("path"), rec.path);
        settings.setValue(QStringLiteral("enabled"), rec.enabled);
        settings.setValue(QStringLiteral("popupPath"), rec.popupPath);
        settings.setValue(QStringLiteral("sidePanelPath"), rec.sidePanelPath);
        settings.setValue(QStringLiteral("optionsPath"), rec.optionsPath);
    }
    settings.endArray();
    settings.sync();
}

int ExtensionRegistry::findIndex(const QString &extensionId) const {
    for (int i = 0; i < m_extensions.size(); ++i) {
        if (m_extensions.at(i).id == extensionId)
            return i;
    }
    return -1;
}

void ExtensionRegistry::applyRecordToEngine(ExtensionRecord &rec) {
#if WAYPOINT_HAS_WEBENGINE_EXTENSIONS
    if (!m_profile || m_privateMode || m_profile->isOffTheRecord()) {
        rec.loadedInEngine = false;
        rec.loadRequested = false;
        rec.engineStatus = rec.enabled ? tr("Waiting for browser profile") : tr("Disabled");
        return;
    }
    auto *mgr = m_profile->extensionManager();
    if (!mgr) {
        rec.loadedInEngine = false;
        rec.loadRequested = false;
        rec.engineStatus = tr("WebEngine extension manager unavailable");
        return;
    }
    if (rec.enabled) {
        if (!rec.loadedInEngine && !rec.loadRequested) {
            rec.loadRequested = true;
            rec.engineStatus = tr("Load requested…");
            mgr->loadExtension(rec.path);
        }
    } else {
        if (rec.loadedInEngine || rec.loadRequested)
            unloadFromEngine(rec);
        rec.loadedInEngine = false;
        rec.loadRequested = false;
        rec.engineStatus = tr("Disabled");
    }
#else
    rec.loadedInEngine = false;
    rec.loadRequested = false;
    rec.engineStatus = rec.enabled ? tr("Requires Qt 6.10+ WebEngine") : tr("Disabled");
#endif
}

void ExtensionRegistry::unloadFromEngine(const ExtensionRecord &rec) {
#if WAYPOINT_HAS_WEBENGINE_EXTENSIONS
    if (!m_profile || m_privateMode || m_profile->isOffTheRecord())
        return;
    auto *mgr = m_profile->extensionManager();
    if (!mgr)
        return;
    for (const QWebEngineExtensionInfo &info : mgr->extensions()) {
        if (!info.isLoaded())
            continue;
        const QString infoCanonical = QFileInfo(info.path()).canonicalFilePath();
        if ((!infoCanonical.isEmpty() && infoCanonical == rec.path)
                || info.path() == rec.path
                || (!info.name().isEmpty() && info.name() == rec.name)) {
            ++m_pendingUnloads;
            mgr->unloadExtension(info);
            break;
        }
    }
#else
    Q_UNUSED(rec);
#endif
}

void ExtensionRegistry::syncToEngine() {
    for (ExtensionRecord &rec : m_extensions)
        applyRecordToEngine(rec);
    emit changed();
}

QVariantList ExtensionRegistry::extensions() const {
    QVariantList out;
    for (const ExtensionRecord &rec : m_extensions) {
        out.append(QVariantMap{
            {QStringLiteral("id"), rec.id},
            {QStringLiteral("name"), rec.name},
            {QStringLiteral("version"), rec.version},
            {QStringLiteral("description"), rec.description},
            {QStringLiteral("manifestVersion"), rec.manifestVersion},
            {QStringLiteral("path"), rec.path},
            {QStringLiteral("permissions"), rec.permissions},
            {QStringLiteral("hostPermissions"), rec.hostPermissions},
            {QStringLiteral("actionPopup"), rec.actionPopup},
            {QStringLiteral("popupPath"), rec.popupPath},
            {QStringLiteral("sidePanelPath"), rec.sidePanelPath},
            {QStringLiteral("optionsPath"), rec.optionsPath},
            {QStringLiteral("commands"), rec.commands},
            {QStringLiteral("webEngineId"), rec.webEngineId},
            {QStringLiteral("enabled"), rec.enabled},
            {QStringLiteral("loadRequested"), rec.loadRequested},
            {QStringLiteral("loadedInEngine"), rec.loadedInEngine},
            {QStringLiteral("status"), rec.engineStatus}
        });
    }
    return out;
}

QVariantMap ExtensionRegistry::installUnpacked(const QString &directoryPath) {
    if (m_privateMode) {
        m_lastError = tr("Extensions cannot be installed in a private window.");
        emit changed();
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), m_lastError}};
    }
    const QVariantMap info = inspectManifest(directoryPath);
    if (!info.value(QStringLiteral("ok")).toBool()) {
        m_lastError = info.value(QStringLiteral("error")).toString();
        emit changed();
        return info;
    }
    const QString canonicalPath = info.value(QStringLiteral("path")).toString();
    for (const ExtensionRecord &existing : m_extensions) {
        if (existing.path == canonicalPath) {
            m_lastError = tr("That extension folder is already installed.");
            emit changed();
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), m_lastError}};
        }
    }
    if (m_extensions.size() >= kMaxExtensions) {
        m_lastError = tr("Maximum number of installed extensions reached.");
        emit changed();
        return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), m_lastError}};
    }

    ExtensionRecord rec;
    rec.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    rec.name = info.value(QStringLiteral("name")).toString();
    rec.version = info.value(QStringLiteral("version")).toString();
    rec.description = info.value(QStringLiteral("description")).toString();
    rec.manifestVersion = info.value(QStringLiteral("manifestVersion")).toInt();
    rec.path = canonicalPath;
    rec.permissions = info.value(QStringLiteral("permissions")).toStringList();
    rec.hostPermissions = info.value(QStringLiteral("hostPermissions")).toStringList();
    rec.actionPopup = info.value(QStringLiteral("actionPopup")).toString();
    rec.popupPath = info.value(QStringLiteral("popupPath")).toString();
    rec.sidePanelPath = info.value(QStringLiteral("sidePanelPath")).toString();
    rec.optionsPath = info.value(QStringLiteral("optionsPath")).toString();
    rec.commands = info.value(QStringLiteral("commands")).toList();
    rec.enabled = true;
    m_extensions.append(rec);
    applyRecordToEngine(m_extensions.last());

    m_lastError.clear();
    persist();
    emit changed();
    return {{QStringLiteral("ok"), true}, {QStringLiteral("id"), rec.id}, {QStringLiteral("name"), rec.name}};
}

bool ExtensionRegistry::setEnabled(const QString &extensionId, bool enabled) {
    const int idx = findIndex(extensionId);
    if (idx < 0)
        return false;
    if (m_extensions[idx].enabled == enabled)
        return true;
    m_extensions[idx].enabled = enabled;
    applyRecordToEngine(m_extensions[idx]);
    persist();
    emit changed();
    return true;
}

bool ExtensionRegistry::removeExtension(const QString &extensionId) {
    const int idx = findIndex(extensionId);
    if (idx < 0)
        return false;
    unloadFromEngine(m_extensions.at(idx));
    m_extensions.removeAt(idx);
    persist();
    emit changed();
    return true;
}

void ExtensionRegistry::reset() {
    for (const ExtensionRecord &rec : m_extensions)
        unloadFromEngine(rec);
    m_extensions.clear();
    m_lastError.clear();
    if (!m_privateMode && !m_settingsPath.isEmpty())
        QFile::remove(m_settingsPath);
    emit changed();
}

QString ExtensionRegistry::extensionPageUrl(const QString &extensionId, const QString &surface) const {
    if (m_privateMode)
        return {};
    const int idx = findIndex(extensionId);
    if (idx < 0)
        return {};
    const ExtensionRecord &rec = m_extensions.at(idx);
    if (!rec.enabled || !rec.loadedInEngine || !isValidWebEngineId(rec.webEngineId))
        return {};

    QString rawPath;
    if (surface == QStringLiteral("popup"))
        rawPath = rec.popupPath;
    else if (surface == QStringLiteral("sidePanel") || surface == QStringLiteral("side_panel"))
        rawPath = rec.sidePanelPath;
    else if (surface == QStringLiteral("options"))
        rawPath = rec.optionsPath;
    else
        return {};

    const QString cleanPath = normalizeExtensionRelativePath(rawPath);
    if (cleanPath.isEmpty())
        return {};

    return QStringLiteral("chrome-extension://") + rec.webEngineId + QLatin1Char('/') + cleanPath;
}
