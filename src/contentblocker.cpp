#include "contentblocker.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QNetworkReply>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <QQuickWebEngineProfile>
#include <QReadLocker>
#include <QSettings>
#include <QVariantMap>
#include <QWebEngineScript>
#include <QWebEngineUrlRequestInfo>
#include <QWriteLocker>

namespace {

constexpr int kMaxListBytes = 4 * 1024 * 1024;
constexpr auto kDefaultListId = "waypoint-default";
constexpr auto kCosmeticScriptName = "waypoint-cosmetic-blocker";

bool isValidHostname(const QString &candidate) {
    if (candidate.isEmpty() || candidate.size() > 253 || !candidate.contains('.'))
        return false;
    if (candidate.startsWith('.') || candidate.endsWith('.'))
        return false;
    static const QRegularExpression kHostRegex(
        QStringLiteral("^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?(?:\\.[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?)+$"));
    return kHostRegex.match(candidate).hasMatch();
}

bool isSafeSelector(const QString &selector) {
    if (selector.isEmpty() || selector.size() > 512)
        return false;
    if (selector.contains('{') || selector.contains('}') || selector.contains(';'))
        return false;
    const QString lowered = selector.toLower();
    if (lowered.contains(QStringLiteral("</style")) || lowered.contains(QStringLiteral("<script")))
        return false;
    return true;
}

QString baseSiteDomain(const QString &host) {
    const QStringList parts = host.split('.', Qt::SkipEmptyParts);
    if (parts.size() <= 2)
        return host;
    return parts.at(parts.size() - 2) + QLatin1Char('.') + parts.at(parts.size() - 1);
}

QRegularExpression compileEasyListPattern(const QString &pattern) {
    QString expr;
    expr.reserve(pattern.size() * 2 + 8);
    qsizetype start = 0;
    qsizetype end = pattern.size();
    bool anchorEnd = false;

    if (pattern.startsWith(QStringLiteral("||"))) {
        start = 2;
        expr += QStringLiteral("^[a-z][a-z0-9+.-]*://([^/?#]*\\.)?");
    } else if (pattern.startsWith('|')) {
        start = 1;
        expr += QLatin1Char('^');
    }

    if (end > start && pattern.at(end - 1) == '|') {
        anchorEnd = true;
        --end;
    }

    for (qsizetype i = start; i < end; ++i) {
        const QChar ch = pattern.at(i);
        if (ch == '*') {
            expr += QStringLiteral(".*");
        } else if (ch == '^') {
            expr += QStringLiteral("(?:[^A-Za-z0-9_.%-]|$)");
        } else {
            expr += QRegularExpression::escape(QString(ch));
        }
    }

    if (anchorEnd)
        expr += QLatin1Char('$');

    QRegularExpression regex(expr, QRegularExpression::CaseInsensitiveOption);
    if (regex.isValid())
        regex.optimize();
    return regex;
}

QString slugifyListName(const QString &name) {
    QString slug;
    slug.reserve(name.size());
    bool lastDash = false;
    for (const QChar ch : name.toLower()) {
        if (ch.isLetterOrNumber()) {
            slug += ch;
            lastDash = false;
        } else if (!lastDash && !slug.isEmpty()) {
            slug += QLatin1Char('-');
            lastDash = true;
        }
    }
    while (slug.endsWith(QLatin1Char('-')))
        slug.chop(1);
    if (slug.isEmpty())
        slug = QStringLiteral("list");
    return QStringLiteral("imported-") + slug.left(48);
}

QString escapeJsonForInlineScript(const QByteArray &json) {
    QString text = QString::fromUtf8(json);
    text.replace(QStringLiteral("</"), QStringLiteral("<\\/"));
    text.replace(QChar(0x2028), QStringLiteral("\\u2028"));
    text.replace(QChar(0x2029), QStringLiteral("\\u2029"));
    return text;
}

} // namespace

ContentBlocker::ContentBlocker(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QWebEngineUrlRequestInterceptor(parent),
      m_profileDirectory(profileDirectory),
      m_privateMode(privateMode) {
    FilterListEntry defaultList;
    defaultList.id = QString::fromLatin1(kDefaultListId);
    defaultList.name = QStringLiteral("Waypoint Built-in Ads & Trackers");
    defaultList.enabled = true;
    defaultList.builtIn = true;
    defaultList.updatedAt = QStringLiteral("2026-01-01T00:00:00Z");
    defaultList.text = defaultFilterListText();
    m_filterLists.append(defaultList);

    loadSettings();
    {
        QWriteLocker locker(&m_lock);
        rebuildRulesLocked();
    }
}

ContentBlocker::~ContentBlocker() {
    for (const auto &profile : m_profiles) {
        if (profile)
            profile->setUrlRequestInterceptor(nullptr);
    }
}

bool ContentBlocker::enabled() const {
    QReadLocker locker(&m_lock);
    return m_enabled;
}

void ContentBlocker::setEnabled(bool enabled) {
    {
        QWriteLocker locker(&m_lock);
        if (m_enabled == enabled)
            return;
        m_enabled = enabled;
    }
    saveSettings();
    syncAllProfiles();
    emit changed();
}

bool ContentBlocker::cosmeticEnabled() const {
    QReadLocker locker(&m_lock);
    return m_cosmeticEnabled;
}

void ContentBlocker::setCosmeticEnabled(bool enabled) {
    {
        QWriteLocker locker(&m_lock);
        if (m_cosmeticEnabled == enabled)
            return;
        m_cosmeticEnabled = enabled;
    }
    saveSettings();
    syncAllProfiles();
    emit changed();
}

QStringList ContentBlocker::allowlistedHosts() const {
    QReadLocker locker(&m_lock);
    return m_allowlistedHosts;
}

QVariantList ContentBlocker::filterLists() const {
    QReadLocker locker(&m_lock);
    QVariantList result;
    result.reserve(m_filterLists.size());
    for (const FilterListEntry &entry : m_filterLists) {
        QVariantMap item;
        item.insert("url", entry.url);
        item.insert("lastError", entry.lastError);
        item.insert("lastUpdated", entry.updatedAt);
        item.insert("updating", entry.updating);
        item.insert(QStringLiteral("id"), entry.id);
        item.insert(QStringLiteral("name"), entry.name);
        item.insert(QStringLiteral("enabled"), entry.enabled);
        item.insert(QStringLiteral("ruleCount"), entry.ruleCount);
        item.insert(QStringLiteral("updatedAt"), entry.updatedAt);
        item.insert(QStringLiteral("builtIn"), entry.builtIn);
        result.append(item);
    }
    return result;
}

QStringList ContentBlocker::customRules() const {
    QReadLocker locker(&m_lock);
    return m_customRules;
}

int ContentBlocker::blockedCount() const {
    return m_blockedCount.loadRelaxed();
}

bool ContentBlocker::shouldBlock(const QUrl &requestUrl, const QUrl &firstPartyUrl) const {
    QReadLocker locker(&m_lock);
    if (!m_enabled || !requestUrl.isValid())
        return false;

    const QString scheme = requestUrl.scheme().toLower();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https")
        && scheme != QStringLiteral("ws") && scheme != QStringLiteral("wss")) {
        return false;
    }

    const QString reqHost = requestUrl.host().toLower();
    if (reqHost.isEmpty() || isLocalOrExemptHost(reqHost))
        return false;

    const QString firstPartyHost = firstPartyUrl.isValid() ? firstPartyUrl.host().toLower() : QString();

    for (const QString &allowed : m_allowlistedHosts) {
        if (hostMatchesDomain(reqHost, allowed))
            return false;
        if (!firstPartyHost.isEmpty() && hostMatchesDomain(firstPartyHost, allowed))
            return false;
    }

    if (matchesDomainSet(reqHost, m_compiled.exceptionDomains))
        return false;

    const QString urlString = requestUrl.toString(QUrl::FullyEncoded);
    for (const NetworkRule &rule : m_compiled.exceptionRules) {
        if (matchesNetworkRule(rule, requestUrl, reqHost, urlString, firstPartyHost))
            return false;
    }

    if (matchesDomainSet(reqHost, m_compiled.blockedDomains))
        return true;

    for (const NetworkRule &rule : m_compiled.networkRules) {
        if (matchesNetworkRule(rule, requestUrl, reqHost, urlString, firstPartyHost))
            return true;
    }

    return false;
}

QString ContentBlocker::cosmeticCssForHost(const QString &host) const {
    QReadLocker locker(&m_lock);
    if (!m_enabled || !m_cosmeticEnabled)
        return {};

    const QString normalized = normalizeHost(host);
    if (normalized.isEmpty() || isLocalOrExemptHost(normalized))
        return {};

    for (const QString &allowed : m_allowlistedHosts) {
        if (hostMatchesDomain(normalized, allowed))
            return {};
    }

    QSet<QString> suppressed;
    for (const CosmeticRule &rule : m_compiled.cosmeticExceptionRules) {
        if (matchesDomainConstraints(normalized, rule.includeDomains, rule.excludeDomains))
            suppressed.insert(rule.selector);
    }

    QStringList selectors;
    QSet<QString> seen;
    for (const CosmeticRule &rule : m_compiled.cosmeticHideRules) {
        if (suppressed.contains(rule.selector) || seen.contains(rule.selector))
            continue;
        if (matchesDomainConstraints(normalized, rule.includeDomains, rule.excludeDomains)) {
            seen.insert(rule.selector);
            selectors.append(rule.selector);
        }
    }

    if (selectors.isEmpty())
        return {};

    return selectors.join(QStringLiteral(", ")) + QStringLiteral(" { display: none !important; }");
}

void ContentBlocker::attachToProfile(QObject *profileObj) {
    auto *profile = qobject_cast<QQuickWebEngineProfile *>(profileObj);
    if (!profile)
        return;

    profile->setUrlRequestInterceptor(this);

    bool tracked = false;
    for (qsizetype i = m_profiles.size() - 1; i >= 0; --i) {
        if (m_profiles.at(i).isNull()) {
            m_profiles.removeAt(i);
        } else if (m_profiles.at(i).data() == profile) {
            tracked = true;
        }
    }
    if (!tracked)
        m_profiles.append(QPointer<QQuickWebEngineProfile>(profile));

    QString source;
    {
        QReadLocker locker(&m_lock);
        source = buildCosmeticScriptSourceLocked();
    }
    syncProfileScripts(profile, source);
}

void ContentBlocker::setHostAllowlisted(const QString &host, bool allowed) {
    const QString normalized = normalizeHost(host);
    if (normalized.isEmpty())
        return;

    bool modified = false;
    {
        QWriteLocker locker(&m_lock);
        const bool exists = m_allowlistedHosts.contains(normalized);
        if (allowed && !exists) {
            m_allowlistedHosts.append(normalized);
            m_allowlistedHosts.sort();
            modified = true;
        } else if (!allowed && exists) {
            m_allowlistedHosts.removeAll(normalized);
            modified = true;
        }
    }

    if (!modified)
        return;

    saveSettings();
    syncAllProfiles();
    emit changed();
}

bool ContentBlocker::isHostAllowlisted(const QString &host) const {
    const QString normalized = normalizeHost(host);
    if (normalized.isEmpty())
        return false;
    QReadLocker locker(&m_lock);
    for (const QString &allowed : m_allowlistedHosts) {
        if (hostMatchesDomain(normalized, allowed))
            return true;
    }
    return false;
}

bool ContentBlocker::setFilterListEnabled(const QString &id, bool enabled) {
    bool found = false;
    bool modified = false;
    {
        QWriteLocker locker(&m_lock);
        for (FilterListEntry &entry : m_filterLists) {
            if (entry.id == id) {
                found = true;
                if (entry.enabled != enabled) {
                    entry.enabled = enabled;
                    modified = true;
                    rebuildRulesLocked();
                }
                break;
            }
        }
    }
    if (!found)
        return false;
    if (modified) {
        saveSettings();
        syncAllProfiles();
        emit changed();
    }
    return true;
}

bool ContentBlocker::addCustomRule(const QString &rule) {
    const QString trimmed = rule.trimmed();
    if (trimmed.isEmpty())
        return false;

    CompiledRules probe;
    if (!parseSingleRule(trimmed, &probe))
        return false;

    {
        QWriteLocker locker(&m_lock);
        if (m_customRules.contains(trimmed))
            return false;
        m_customRules.append(trimmed);
        rebuildRulesLocked();
    }

    saveSettings();
    syncAllProfiles();
    emit changed();
    return true;
}

bool ContentBlocker::removeCustomRule(const QString &rule) {
    const QString trimmed = rule.trimmed();
    if (trimmed.isEmpty())
        return false;

    bool removed = false;
    {
        QWriteLocker locker(&m_lock);
        if (m_customRules.removeAll(trimmed) > 0) {
            removed = true;
            rebuildRulesLocked();
        }
    }

    if (!removed)
        return false;

    saveSettings();
    syncAllProfiles();
    emit changed();
    return true;
}

bool ContentBlocker::importFilterList(const QString &name, const QString &text) {
    const QString cleanName = name.trimmed();
    const QString cleanText = text.trimmed();
    if (cleanName.isEmpty() || cleanText.isEmpty())
        return false;

    CompiledRules probe;
    const int count = parseRulesInto(cleanText, &probe);
    if (count <= 0)
        return false;

    const QString id = slugifyListName(cleanName);
    const QString timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

    {
        QWriteLocker locker(&m_lock);
        bool updated = false;
        for (FilterListEntry &entry : m_filterLists) {
            if (!entry.builtIn && entry.url.isEmpty() && (entry.id == id || entry.name.compare(cleanName, Qt::CaseInsensitive) == 0)) {
                entry.name = cleanName;
                entry.text = cleanText;
                entry.updatedAt = timestamp;
                entry.ruleCount = count;
                entry.enabled = true;
                updated = true;
                break;
            }
        }
        if (!updated) {
            FilterListEntry entry;
            entry.id = id;
            entry.name = cleanName;
            entry.enabled = true;
            entry.builtIn = false;
            entry.updatedAt = timestamp;
            entry.text = cleanText;
            entry.ruleCount = count;
            m_filterLists.append(entry);
        }
        rebuildRulesLocked();
    }

    saveSettings();
    syncAllProfiles();
    emit changed();
    return true;
}

bool ContentBlocker::removeFilterList(const QString &id) {
    bool removed = false;
    {
        QWriteLocker locker(&m_lock);
        for (qsizetype i = 0; i < m_filterLists.size(); ++i) {
            if (m_filterLists.at(i).id == id) {
                if (m_filterLists.at(i).builtIn)
                    return false;
                m_filterLists.removeAt(i);
                removed = true;
                rebuildRulesLocked();
                break;
            }
        }
    }

    if (!removed)
        return false;

    saveSettings();
    syncAllProfiles();
    emit changed();
    return true;
}

void ContentBlocker::resetBlockedCount() {
    if (m_blockedCount.fetchAndStoreRelaxed(0) != 0)
        emit statsChanged();
}

void ContentBlocker::reset() {
    {
        QWriteLocker locker(&m_lock);
        m_enabled = true;
        m_cosmeticEnabled = true;
        m_allowlistedHosts.clear();
        m_customRules.clear();
        m_filterLists.clear();

        FilterListEntry defaultList;
        defaultList.id = QString::fromLatin1(kDefaultListId);
        defaultList.name = QStringLiteral("Waypoint Built-in Ads & Trackers");
        defaultList.enabled = true;
        defaultList.builtIn = true;
        defaultList.updatedAt = QStringLiteral("2026-01-01T00:00:00Z");
        defaultList.text = defaultFilterListText();
        m_filterLists.append(defaultList);

        rebuildRulesLocked();
    }
    m_blockedCount.storeRelaxed(0);
    syncAllProfiles();
    emit changed();
    emit statsChanged();
}

void ContentBlocker::interceptRequest(QWebEngineUrlRequestInfo &info) {
    if (shouldBlock(info.requestUrl(), info.firstPartyUrl())) {
        info.block(true);
        m_blockedCount.fetchAndAddRelaxed(1);
        QMetaObject::invokeMethod(this, [this]() { emit statsChanged(); }, Qt::QueuedConnection);
    }
}

void ContentBlocker::loadSettings() {
    if (m_profileDirectory.isEmpty())
        return;

    const QString iniPath = QDir(m_profileDirectory).filePath(QStringLiteral("privacy.ini"));
    if (!QFileInfo::exists(iniPath))
        return;

    QSettings settings(iniPath, QSettings::IniFormat);
    QWriteLocker locker(&m_lock);

    m_enabled = settings.value(QStringLiteral("blocker/enabled"), true).toBool();
    m_cosmeticEnabled = settings.value(QStringLiteral("blocker/cosmeticEnabled"), true).toBool();

    m_allowlistedHosts.clear();
    const QStringList rawHosts = settings.value(QStringLiteral("blocker/allowlistedHosts")).toStringList();
    for (const QString &host : rawHosts) {
        const QString normalized = normalizeHost(host);
        if (!normalized.isEmpty() && !m_allowlistedHosts.contains(normalized))
            m_allowlistedHosts.append(normalized);
    }
    m_allowlistedHosts.sort();

    m_customRules.clear();
    const QStringList rawRules = settings.value(QStringLiteral("blocker/customRules")).toStringList();
    for (const QString &rule : rawRules) {
        const QString trimmed = rule.trimmed();
        if (!trimmed.isEmpty() && !m_customRules.contains(trimmed))
            m_customRules.append(trimmed);
    }

    const bool defaultEnabled = settings.value(QStringLiteral("blocker/defaultListEnabled"), true).toBool();
    for (FilterListEntry &entry : m_filterLists) {
        if (entry.builtIn && entry.id == QString::fromLatin1(kDefaultListId))
            entry.enabled = defaultEnabled;
    }

    const QByteArray importedJson = settings.value(QStringLiteral("blocker/importedLists")).toString().toUtf8();
    if (!importedJson.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(importedJson);
        if (doc.isArray()) {
            const QJsonArray array = doc.array();
            for (const QJsonValue &val : array) {
                const QJsonObject obj = val.toObject();
                const QString id = obj.value(QStringLiteral("id")).toString().trimmed();
                const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
                const QString text = obj.value(QStringLiteral("text")).toString();
                const QString url = obj.value("url").toString();
                if (!url.isEmpty() && (m_privateMode || !validSubscriptionUrl(url) || text.toUtf8().size() > kMaxListBytes))
                    continue;
                if (id.isEmpty() || name.isEmpty() || (text.isEmpty() && url.isEmpty()) || id == QString::fromLatin1(kDefaultListId))
                    continue;
                FilterListEntry entry;
                entry.id = id;
                entry.url = url;
                entry.lastError = obj.value("lastError").toString();
                entry.name = name;
                entry.enabled = obj.value(QStringLiteral("enabled")).toBool(true);
                entry.builtIn = false;
                entry.updatedAt = obj.value(QStringLiteral("updatedAt")).toString();
                entry.text = text;
                m_filterLists.append(entry);
            }
        }
    }
}

void ContentBlocker::saveSettings() const {
    if (m_privateMode || m_profileDirectory.isEmpty())
        return;

    QDir().mkpath(m_profileDirectory);
    const QString iniPath = QDir(m_profileDirectory).filePath(QStringLiteral("privacy.ini"));
    QSettings settings(iniPath, QSettings::IniFormat);

    QReadLocker locker(&m_lock);
    settings.setValue(QStringLiteral("blocker/enabled"), m_enabled);
    settings.setValue(QStringLiteral("blocker/cosmeticEnabled"), m_cosmeticEnabled);
    settings.setValue(QStringLiteral("blocker/allowlistedHosts"), m_allowlistedHosts);
    settings.setValue(QStringLiteral("blocker/customRules"), m_customRules);

    bool defaultEnabled = true;
    QJsonArray imported;
    for (const FilterListEntry &entry : m_filterLists) {
        if (entry.builtIn && entry.id == QString::fromLatin1(kDefaultListId)) {
            defaultEnabled = entry.enabled;
        } else if (!entry.builtIn) {
            QJsonObject obj;
            obj.insert("url", entry.url);
            obj.insert("lastError", entry.lastError);
            obj.insert("lastUpdated", entry.updatedAt);
            obj.insert("ruleCount", entry.ruleCount);
            obj.insert(QStringLiteral("id"), entry.id);
            obj.insert(QStringLiteral("name"), entry.name);
            obj.insert(QStringLiteral("enabled"), entry.enabled);
            obj.insert(QStringLiteral("updatedAt"), entry.updatedAt);
            obj.insert(QStringLiteral("text"), entry.text);
            imported.append(obj);
        }
    }
    settings.setValue(QStringLiteral("blocker/defaultListEnabled"), defaultEnabled);
    settings.setValue(QStringLiteral("blocker/importedLists"),
                      QString::fromUtf8(QJsonDocument(imported).toJson(QJsonDocument::Compact)));
    settings.sync();
}

void ContentBlocker::rebuildRulesLocked() {
    m_compiled = CompiledRules{};

    for (FilterListEntry &entry : m_filterLists) {
        if (!entry.url.isEmpty()) {
            if (!entry.cached) {
                entry.cached = std::make_shared<CompiledRules>();
                entry.ruleCount = parseRulesInto(entry.text, entry.cached.get());
            }
            if (!entry.enabled)
                continue;
            const auto &rules = *entry.cached;
            m_compiled.blockedDomains.unite(rules.blockedDomains);
            m_compiled.exceptionDomains.unite(rules.exceptionDomains);
            m_compiled.networkRules += rules.networkRules;
            m_compiled.exceptionRules += rules.exceptionRules;
            m_compiled.cosmeticHideRules += rules.cosmeticHideRules;
            m_compiled.cosmeticExceptionRules += rules.cosmeticExceptionRules;
        } else if (entry.enabled) {
            entry.ruleCount = parseRulesInto(entry.text, &m_compiled);
        } else {
            CompiledRules probe;
            entry.ruleCount = parseRulesInto(entry.text, &probe);
        }
    }

    for (const QString &rule : m_customRules)
        parseSingleRule(rule, &m_compiled);
}

int ContentBlocker::parseRulesInto(const QString &text, CompiledRules *compiled) {
    int count = 0;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (parseSingleRule(line, compiled))
            ++count;
    }
    return count;
}

bool ContentBlocker::parseSingleRule(const QString &rawLine, CompiledRules *compiled) {
    QString line = rawLine.trimmed();
    if (line.isEmpty() || line.startsWith(QLatin1Char('!')) || line.startsWith(QStringLiteral("[Adblock")))
        return false;

    // Ignore plain shell/hosts comments, but keep cosmetic rules starting with ## or #@#
    if (line.startsWith(QLatin1Char('#'))
        && !line.startsWith(QStringLiteral("##"))
        && !line.startsWith(QStringLiteral("#@#"))) {
        return false;
    }

    // Cosmetic exception: [domains]#@#selector
    const qsizetype cosmeticExcIdx = line.indexOf(QStringLiteral("#@#"));
    if (cosmeticExcIdx >= 0) {
        const QString domainPart = line.left(cosmeticExcIdx).trimmed();
        const QString selector = line.mid(cosmeticExcIdx + 3).trimmed();
        if (!isSafeSelector(selector))
            return false;

        CosmeticRule rule;
        rule.isException = true;
        rule.selector = selector;
        if (!domainPart.isEmpty()) {
            const QStringList parts = domainPart.split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (QString part : parts) {
                part = part.trimmed().toLower();
                if (part.isEmpty())
                    continue;
                const bool negate = part.startsWith(QLatin1Char('~'));
                if (negate)
                    part.remove(0, 1);
                const QString host = normalizeHost(part);
                if (host.isEmpty())
                    continue;
                if (negate)
                    rule.excludeDomains.append(host);
                else
                    rule.includeDomains.append(host);
            }
        }
        if (compiled)
            compiled->cosmeticExceptionRules.append(rule);
        return true;
    }

    // Cosmetic hiding: [domains]##selector
    const qsizetype cosmeticIdx = line.indexOf(QStringLiteral("##"));
    if (cosmeticIdx >= 0) {
        const QString domainPart = line.left(cosmeticIdx).trimmed();
        const QString selector = line.mid(cosmeticIdx + 2).trimmed();
        if (!isSafeSelector(selector))
            return false;

        CosmeticRule rule;
        rule.isException = false;
        rule.selector = selector;
        if (!domainPart.isEmpty()) {
            const QStringList parts = domainPart.split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (QString part : parts) {
                part = part.trimmed().toLower();
                if (part.isEmpty())
                    continue;
                const bool negate = part.startsWith(QLatin1Char('~'));
                if (negate)
                    part.remove(0, 1);
                const QString host = normalizeHost(part);
                if (host.isEmpty())
                    continue;
                if (negate)
                    rule.excludeDomains.append(host);
                else
                    rule.includeDomains.append(host);
            }
        }
        if (compiled)
            compiled->cosmeticHideRules.append(rule);
        return true;
    }

    // Network rule
    bool isException = false;
    if (line.startsWith(QStringLiteral("@@"))) {
        isException = true;
        line.remove(0, 2);
        line = line.trimmed();
    }
    if (line.isEmpty())
        return false;

    // Hosts-file syntax: "0.0.0.0 ads.example.com" or "127.0.0.1 ads.example.com"
    if (line.startsWith(QStringLiteral("0.0.0.0 ")) || line.startsWith(QStringLiteral("0.0.0.0\t"))
        || line.startsWith(QStringLiteral("127.0.0.1 ")) || line.startsWith(QStringLiteral("127.0.0.1\t"))) {
        const QStringList tokens = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (tokens.size() >= 2) {
            const QString host = normalizeHost(tokens.at(1));
            if (isValidHostname(host) && !isLocalOrExemptHost(host)) {
                if (compiled) {
                    if (isException)
                        compiled->exceptionDomains.insert(host);
                    else
                        compiled->blockedDomains.insert(host);
                }
                return true;
            }
        }
        return false;
    }

    // Parse optional $options suffix
    QString pattern = line;
    QString optionsPart;
    const qsizetype dollarIdx = line.lastIndexOf(QLatin1Char('$'));
    if (dollarIdx > 0) {
        pattern = line.left(dollarIdx).trimmed();
        optionsPart = line.mid(dollarIdx + 1).trimmed();
    }

    if (pattern.isEmpty())
        return false;

    NetworkRule rule;
    rule.isException = isException;
    bool hasOptions = false;

    if (!optionsPart.isEmpty()) {
        const QStringList opts = optionsPart.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &rawOpt : opts) {
            const QString opt = rawOpt.trimmed().toLower();
            if (opt == QStringLiteral("third-party") || opt == QStringLiteral("3p")) {
                rule.thirdPartyOnly = true;
                hasOptions = true;
            } else if (opt == QStringLiteral("~third-party") || opt == QStringLiteral("~3p")
                       || opt == QStringLiteral("first-party") || opt == QStringLiteral("1p")) {
                rule.firstPartyOnly = true;
                hasOptions = true;
            } else if (opt.startsWith(QStringLiteral("domain="))) {
                const QStringList doms = opt.mid(7).split(QLatin1Char('|'), Qt::SkipEmptyParts);
                for (QString d : doms) {
                    const bool negate = d.startsWith(QLatin1Char('~'));
                    if (negate)
                        d.remove(0, 1);
                    const QString host = normalizeHost(d);
                    if (host.isEmpty())
                        continue;
                    if (negate)
                        rule.excludeDomains.append(host);
                    else
                        rule.includeDomains.append(host);
                    hasOptions = true;
                }
            }
        }
    }

    // Fast path 1: Pure domain anchor `||domain.com^` or `||domain.com`
    if (pattern.startsWith(QStringLiteral("||"))) {
        QString candidate = pattern.mid(2);
        if (candidate.endsWith(QLatin1Char('^')))
            candidate.chop(1);
        const QString lowerCandidate = candidate.toLower();
        if (isValidHostname(lowerCandidate)) {
            if (isLocalOrExemptHost(lowerCandidate))
                return false;
            if (!hasOptions) {
                if (compiled) {
                    if (isException)
                        compiled->exceptionDomains.insert(lowerCandidate);
                    else
                        compiled->blockedDomains.insert(lowerCandidate);
                }
                return true;
            }
            rule.domain = lowerCandidate;
            if (compiled) {
                if (isException)
                    compiled->exceptionRules.append(rule);
                else
                    compiled->networkRules.append(rule);
            }
            return true;
        }
    }

    // Fast path 2: Plain domain rule `ads.example.com`
    const QString lowerPattern = pattern.toLower();
    if (!pattern.contains('/') && !pattern.contains('*') && !pattern.contains('|') && !pattern.contains('^')
        && isValidHostname(lowerPattern)) {
        if (isLocalOrExemptHost(lowerPattern))
            return false;
        if (!hasOptions) {
            if (compiled) {
                if (isException)
                    compiled->exceptionDomains.insert(lowerPattern);
                else
                    compiled->blockedDomains.insert(lowerPattern);
            }
            return true;
        }
        rule.domain = lowerPattern;
        if (compiled) {
            if (isException)
                compiled->exceptionRules.append(rule);
            else
                compiled->networkRules.append(rule);
        }
        return true;
    }

    // General EasyList wildcard / URL pattern
    if (pattern.size() < 3 || pattern == QStringLiteral("***"))
        return false;

    const QRegularExpression regex = compileEasyListPattern(pattern);
    if (!regex.isValid())
        return false;

    rule.urlPattern = regex;
    rule.hasUrlPattern = true;
    if (compiled) {
        if (isException)
            compiled->exceptionRules.append(rule);
        else
            compiled->networkRules.append(rule);
    }
    return true;
}

bool ContentBlocker::matchesNetworkRule(const NetworkRule &rule, const QUrl &requestUrl,
                                        const QString &requestHost, const QString &requestUrlString,
                                        const QString &firstPartyHost) {
    Q_UNUSED(requestUrl);

    if (rule.thirdPartyOnly) {
        if (firstPartyHost.isEmpty() || !isThirdParty(requestHost, firstPartyHost))
            return false;
    } else if (rule.firstPartyOnly) {
        if (!firstPartyHost.isEmpty() && isThirdParty(requestHost, firstPartyHost))
            return false;
    }

    if (!rule.includeDomains.isEmpty() || !rule.excludeDomains.isEmpty()) {
        const QString contextHost = firstPartyHost.isEmpty() ? requestHost : firstPartyHost;
        if (!matchesDomainConstraints(contextHost, rule.includeDomains, rule.excludeDomains))
            return false;
    }

    if (!rule.domain.isEmpty())
        return hostMatchesDomain(requestHost, rule.domain);

    if (rule.hasUrlPattern)
        return rule.urlPattern.match(requestUrlString).hasMatch();

    return false;
}

bool ContentBlocker::matchesDomainSet(const QString &host, const QSet<QString> &domains) {
    if (domains.isEmpty() || host.isEmpty())
        return false;
    if (domains.contains(host))
        return true;

    qsizetype dot = host.indexOf(QLatin1Char('.'));
    while (dot > 0 && dot + 1 < host.size()) {
        const QString suffix = host.mid(dot + 1);
        if (domains.contains(suffix))
            return true;
        dot = host.indexOf(QLatin1Char('.'), dot + 1);
    }
    return false;
}

bool ContentBlocker::matchesDomainConstraints(const QString &host, const QStringList &includeDomains,
                                              const QStringList &excludeDomains) {
    for (const QString &excluded : excludeDomains) {
        if (hostMatchesDomain(host, excluded))
            return false;
    }
    if (includeDomains.isEmpty())
        return true;
    for (const QString &included : includeDomains) {
        if (hostMatchesDomain(host, included))
            return true;
    }
    return false;
}

bool ContentBlocker::hostMatchesDomain(const QString &host, const QString &domain) {
    if (host.isEmpty() || domain.isEmpty())
        return false;
    if (host == domain)
        return true;
    return host.size() > domain.size()
        && host.endsWith(domain)
        && host.at(host.size() - domain.size() - 1) == QLatin1Char('.');
}

bool ContentBlocker::isLocalOrExemptHost(const QString &host) {
    if (host == QStringLiteral("localhost")
        || host == QStringLiteral("127.0.0.1")
        || host == QStringLiteral("::1")
        || host == QStringLiteral("[::1]")
        || host == QStringLiteral("0.0.0.0")
        || host.endsWith(QStringLiteral(".localhost"))) {
        return true;
    }
    return false;
}

bool ContentBlocker::isThirdParty(const QString &requestHost, const QString &firstPartyHost) {
    if (requestHost.isEmpty() || firstPartyHost.isEmpty())
        return false;
    return baseSiteDomain(requestHost) != baseSiteDomain(firstPartyHost);
}

QString ContentBlocker::normalizeHost(const QString &input) {
    QString value = input.trimmed().toLower();
    if (value.isEmpty())
        return {};
    if (value.contains(QStringLiteral("://"))) {
        const QUrl url(value);
        value = url.host().toLower();
    } else {
        const qsizetype slash = value.indexOf(QLatin1Char('/'));
        if (slash >= 0)
            value = value.left(slash);
        const qsizetype colon = value.indexOf(QLatin1Char(':'));
        if (colon >= 0)
            value = value.left(colon);
    }
    while (value.startsWith(QLatin1Char('.')))
        value.remove(0, 1);
    while (value.endsWith(QLatin1Char('.')))
        value.chop(1);
    if (value.isEmpty() || value.contains(QLatin1Char(' ')) || value.contains(QLatin1Char('\t')))
        return {};
    static const QRegularExpression kAllowedHostChars(QStringLiteral("^[a-z0-9._-]+$"));
    if (!kAllowedHostChars.match(value).hasMatch())
        return {};
    return value;
}

QString ContentBlocker::defaultFilterListText() {
    return QStringLiteral(
        "! Waypoint Built-in Ads & Trackers\n"
        "||doubleclick.net^\n"
        "||googlesyndication.com^\n"
        "||googleadservices.com^\n"
        "||google-analytics.com^\n"
        "||googletagmanager.com^\n"
        "||adservice.google.com^\n"
        "||pagead2.googlesyndication.com^\n"
        "||adnxs.com^\n"
        "||adsrvr.org^\n"
        "||advertising.com^\n"
        "||amazon-adsystem.com^\n"
        "||criteo.com^\n"
        "||criteo.net^\n"
        "||outbrain.com^\n"
        "||taboola.com^\n"
        "||scorecardresearch.com^\n"
        "||quantserve.com^\n"
        "||pubmatic.com^\n"
        "||rubiconproject.com^\n"
        "||openx.net^\n"
        "||casalemedia.com^\n"
        "||moatads.com^\n"
        "||hotjar.com^\n"
        "||fullstory.com^\n"
        "||mixpanel.com^\n"
        "||segment.io^\n"
        "||amplitude.com^\n"
        "||clarity.ms^\n"
        "||ads.twitter.com^\n"
        "||analytics.tiktok.com^\n"
        "||connect.facebook.net^\n"
        "||pixel.facebook.com^\n"
        "||bat.bing.com^\n"
        "||adroll.com^\n"
        "||zedo.com^\n"
        "||revcontent.com^\n"
        "||mgid.com^\n"
        "||media.net^\n"
        "||yieldmo.com^\n"
        "||sharethrough.com^\n"
        "##.ad-banner\n"
        "##.sponsored-ad\n"
        "##.ad-slot\n"
        "##.ad-container\n"
        "##.ad-wrapper\n"
        "##.advertisement\n"
        "##[data-ad-slot]\n"
        "##[data-ad-unit]\n"
        "##[data-google-query-id]\n"
        "##ins.adsbygoogle\n"
        "##iframe[src*=\"doubleclick.net\"]\n"
        "##iframe[src*=\"googlesyndication.com\"]\n");
}

QString ContentBlocker::buildCosmeticScriptSourceLocked() const {
    if (!m_enabled || !m_cosmeticEnabled || m_compiled.cosmeticHideRules.isEmpty())
        return {};

    QJsonArray allowlisted;
    for (const QString &host : m_allowlistedHosts)
        allowlisted.append(host);

    auto serializeRules = [](const QList<CosmeticRule> &rules) {
        QJsonArray arr;
        for (const CosmeticRule &rule : rules) {
            QJsonObject obj;
            obj.insert(QStringLiteral("s"), rule.selector);
            if (!rule.includeDomains.isEmpty()) {
                QJsonArray inc;
                for (const QString &d : rule.includeDomains)
                    inc.append(d);
                obj.insert(QStringLiteral("i"), inc);
            }
            if (!rule.excludeDomains.isEmpty()) {
                QJsonArray exc;
                for (const QString &d : rule.excludeDomains)
                    exc.append(d);
                obj.insert(QStringLiteral("e"), exc);
            }
            arr.append(obj);
        }
        return arr;
    };

    QJsonObject payload;
    payload.insert(QStringLiteral("allow"), allowlisted);
    payload.insert(QStringLiteral("hide"), serializeRules(m_compiled.cosmeticHideRules));
    payload.insert(QStringLiteral("exc"), serializeRules(m_compiled.cosmeticExceptionRules));

    const QString json = escapeJsonForInlineScript(QJsonDocument(payload).toJson(QJsonDocument::Compact));

    return QStringLiteral(
        "(function(){\n"
        "  'use strict';\n"
        "  const proto = location.protocol;\n"
        "  if (proto !== 'http:' && proto !== 'https:') return;\n"
        "  const host = (location.hostname || '').toLowerCase();\n"
        "  if (!host || host === 'localhost' || host === '127.0.0.1' || host === '::1' || host.endsWith('.localhost')) return;\n"
        "  const cfg = %1;\n"
        "  const matchDom = (h, d) => h === d || (h.length > d.length && h.endsWith(d) && h.charCodeAt(h.length - d.length - 1) === 46);\n"
        "  if (cfg.allow.some(d => matchDom(host, d))) return;\n"
        "  const matchRule = (r) => {\n"
        "    if (r.e && r.e.some(d => matchDom(host, d))) return false;\n"
        "    if (!r.i || !r.i.length) return true;\n"
        "    return r.i.some(d => matchDom(host, d));\n"
        "  };\n"
        "  const suppressed = new Set();\n"
        "  for (const r of cfg.exc) { if (matchRule(r)) suppressed.add(r.s); }\n"
        "  const selectors = [];\n"
        "  const seen = new Set();\n"
        "  for (const r of cfg.hide) {\n"
        "    if (suppressed.has(r.s) || seen.has(r.s)) continue;\n"
        "    if (matchRule(r)) { seen.add(r.s); selectors.push(r.s); }\n"
        "  }\n"
        "  const id = 'waypoint-cosmetic-blocker-style';\n"
        "  let style = document.getElementById(id);\n"
        "  if (!selectors.length) { if (style) style.remove(); return; }\n"
        "  const css = selectors.join(', ') + ' { display: none !important; }';\n"
        "  if (!style) {\n"
        "    style = document.createElement('style');\n"
        "    style.id = id;\n"
        "    (document.head || document.documentElement).appendChild(style);\n"
        "  }\n"
        "  style.textContent = css;\n"
        "})();\n").arg(json);
}

void ContentBlocker::syncProfileScripts(QQuickWebEngineProfile *profile, const QString &source) const {
    if (!profile)
        return;

    QObject *scripts = profile->property("userScripts").value<QObject *>();
    if (!scripts)
        return;

    const QString scriptName = QString::fromLatin1(kCosmeticScriptName);
    QList<QWebEngineScript> existing;
    if (QMetaObject::invokeMethod(scripts, "find", qReturnArg(existing), scriptName)) {
        for (const QWebEngineScript &oldScript : existing)
            QMetaObject::invokeMethod(scripts, "remove", oldScript);
    }

    if (source.isEmpty())
        return;

    QWebEngineScript script;
    script.setName(scriptName);
    script.setSourceCode(source);
    script.setInjectionPoint(QWebEngineScript::DocumentReady);
    script.setWorldId(QWebEngineScript::ApplicationWorld);
    script.setRunsOnSubFrames(true);
    QMetaObject::invokeMethod(scripts, "insert", script);
}

void ContentBlocker::syncAllProfiles() {
    QString source;
    {
        QReadLocker locker(&m_lock);
        source = buildCosmeticScriptSourceLocked();
    }
    for (qsizetype i = m_profiles.size() - 1; i >= 0; --i) {
        if (m_profiles.at(i).isNull()) {
            m_profiles.removeAt(i);
            continue;
        }
        syncProfileScripts(m_profiles.at(i).data(), source);
    }
}


bool ContentBlocker::validSubscriptionUrl(const QString &raw) {
    const QUrl url(raw, QUrl::StrictMode);
    if (raw.size() > 2048 || !url.isValid() || url.host().isEmpty()
            || url.authority().contains('@') || url.hasFragment())
        return false;
    return url.scheme() == "https" || (url.scheme() == "http"
        && (url.host() == "localhost" || url.host() == "127.0.0.1"));
}

bool ContentBlocker::addSubscription(const QString &name, const QString &url) {
    if (m_privateMode || name.trimmed().isEmpty() || !validSubscriptionUrl(url))
        return false;
    FilterListEntry entry;
    entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    entry.name = name.trimmed().left(100);
    entry.url = url;
    {
        QWriteLocker locker(&m_lock);
        for (const auto &list : std::as_const(m_filterLists))
            if (list.url == url)
                return false;
        m_filterLists.append(entry);
    }
    saveSettings();
    return refreshSubscription(entry.id);
}

bool ContentBlocker::refreshSubscription(const QString &id) {
    if (m_privateMode)
        return false;
    QString url;
    {
        QWriteLocker locker(&m_lock);
        for (auto &entry : m_filterLists) {
            if (entry.id == id && entry.enabled && !entry.updating && validSubscriptionUrl(entry.url)) {
                entry.updating = true;
                url = entry.url;
                break;
            }
        }
    }
    if (url.isEmpty())
        return false;

    QNetworkRequest request{QUrl(url)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setRawHeader("Accept-Encoding", "identity");
    auto *reply = m_network.get(request);
    reply->setReadBufferSize(kMaxListBytes + 1);
    QTimer::singleShot(15000, reply, [reply] {
        if (reply->isRunning())
            reply->abort();
    });
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > kMaxListBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError
                || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
                || reply->bytesAvailable() > kMaxListBytes
                || reply->header(QNetworkRequest::ContentTypeHeader).toString().startsWith("text/html", Qt::CaseInsensitive)) {
            finishSubscription(id, tr("Download failed. Check the URL and the 4 MiB limit."), {});
            return;
        }

        // Compile off the UI thread. Only publish a complete, usable replacement.
        auto result = std::make_shared<FilterListEntry>();
        auto *worker = QThread::create([body = reply->readAll(), result] {
            if (!body.isValidUtf8() || body.contains('\0') || body.count('\n') > 200000
                    || body.trimmed().startsWith('<'))
                return;
            result->cached = std::make_shared<CompiledRules>();
            for (const auto &line : QString::fromUtf8(body).split('\n')) {
                if (line.size() <= 4096 && parseSingleRule(line, result->cached.get())) {
                    if (!result->text.isEmpty())
                        result->text += '\n';
                    result->text += line;
                    ++result->ruleCount;
                }
            }
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        connect(worker, &QThread::finished, this, [this, result, id] {
            finishSubscription(id, result->ruleCount ? QString() : tr("No usable filter rules found."), *result);
        });
        worker->start();
    });
    emit changed();
    return true;
}

void ContentBlocker::finishSubscription(const QString &id, const QString &error, const FilterListEntry &result) {
    bool applied = false;
    bool found = false;
    {
        QWriteLocker locker(&m_lock);
        for (auto &entry : m_filterLists) {
            if (entry.id != id || !entry.updating)
                continue;
            found = true;
            entry.updating = false;
            entry.lastError = error;
            if (error.isEmpty() && entry.enabled) {
                entry.text = result.text;
                entry.cached = result.cached;
                entry.ruleCount = result.ruleCount;
                entry.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
                rebuildRulesLocked();
                applied = true;
            }
            break;
        }
    }
    if (!found)
        return;
    saveSettings();
    if (applied)
        syncAllProfiles();
    emit changed();
}
