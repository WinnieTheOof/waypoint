#include "agentprovider.h"
#include "codexcatalog.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace {

constexpr const char *kCodexId = "codex";
constexpr const char *kClaudeId = "claude";
constexpr const char *kGeminiId = "gemini";
constexpr const char *kAntigravityId = "antigravity";
constexpr const char *kOpenAiApiId = "openai-api";
constexpr const char *kAnthropicApiId = "anthropic-api";
constexpr const char *kGeminiApiId = "gemini-api";

QJsonObject parseOrWrapHttpText(const QString &text) {
    const QJsonObject parsed = AgentProvider::extractJsonObjectFromText(text);
    if (!parsed.isEmpty())
        return parsed;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return {};
    return QJsonObject{
        {QStringLiteral("answer"), trimmed},
        {QStringLiteral("open_url"), QString()},
        {QStringLiteral("find_text"), QString()},
        {QStringLiteral("action"), QJsonObject{
            {QStringLiteral("kind"), QStringLiteral("done")},
            {QStringLiteral("target"), 0},
            {QStringLiteral("value"), QString()},
        }},
    };
}

QJsonObject parseLastJsonObject(const QByteArray &raw) {
    const QByteArray trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return {};
    QJsonParseError err;
    const QJsonDocument direct = QJsonDocument::fromJson(trimmed, &err);
    if (err.error == QJsonParseError::NoError && direct.isObject())
        return direct.object();

    // Some CLIs emit diagnostic lines before the final JSON payload line.
    const QList<QByteArray> lines = trimmed.split('\n');
    for (qsizetype i = lines.size() - 1; i >= 0; --i) {
        const QByteArray line = lines.at(i).trimmed();
        if (!line.startsWith('{'))
            continue;
        QJsonParseError lineErr;
        const QJsonDocument lineDoc = QJsonDocument::fromJson(line, &lineErr);
        if (lineErr.error == QJsonParseError::NoError && lineDoc.isObject())
            return lineDoc.object();
    }
    return AgentProvider::extractJsonObjectFromText(QString::fromUtf8(trimmed));
}

QJsonObject extractClaudeUsage(const QJsonObject &root) {
    const QJsonObject usage = root.value(QStringLiteral("usage")).toObject();
    if (usage.isEmpty())
        return {};
    const qint64 input = usage.value(QStringLiteral("input_tokens")).toInteger(0);
    const qint64 cached = usage.value(QStringLiteral("cache_read_input_tokens")).toInteger(0);
    const qint64 output = usage.value(QStringLiteral("output_tokens")).toInteger(0);
    if (input <= 0 && cached <= 0 && output <= 0)
        return {};
    return QJsonObject{
        {QStringLiteral("input_tokens"), input + cached},
        {QStringLiteral("cached_input_tokens"), cached},
        {QStringLiteral("output_tokens"), output},
        {QStringLiteral("provider"), QString::fromLatin1(kClaudeId)},
    };
}

QJsonObject extractGeminiUsage(const QJsonObject &root) {
    const QJsonObject stats = root.value(QStringLiteral("stats")).toObject();
    if (stats.isEmpty())
        return {};

    qint64 input = 0;
    qint64 cached = 0;
    qint64 output = 0;

    const QJsonObject models = stats.value(QStringLiteral("models")).toObject();
    if (!models.isEmpty()) {
        for (auto it = models.constBegin(); it != models.constEnd(); ++it) {
            const QJsonObject tokens = it.value().toObject().value(QStringLiteral("tokens")).toObject();
            if (tokens.isEmpty())
                continue;
            const qint64 prompt = tokens.value(QStringLiteral("prompt")).toInteger(
                tokens.value(QStringLiteral("input")).toInteger(0));
            const qint64 cache = tokens.value(QStringLiteral("cached")).toInteger(0);
            const qint64 candidates = tokens.value(QStringLiteral("candidates")).toInteger(
                tokens.value(QStringLiteral("output")).toInteger(0));
            input += qMax<qint64>(0, prompt);
            cached += qMax<qint64>(0, cache);
            output += qMax<qint64>(0, candidates);
        }
    } else {
        input = qMax<qint64>(0, stats.value(QStringLiteral("promptTokens")).toInteger(
            stats.value(QStringLiteral("input_tokens")).toInteger(0)));
        cached = qMax<qint64>(0, stats.value(QStringLiteral("cachedTokens")).toInteger(
            stats.value(QStringLiteral("cached_input_tokens")).toInteger(0)));
        output = qMax<qint64>(0, stats.value(QStringLiteral("completionTokens")).toInteger(
            stats.value(QStringLiteral("output_tokens")).toInteger(0)));
    }

    if (input <= 0 && cached <= 0 && output <= 0)
        return {};
    return QJsonObject{
        {QStringLiteral("input_tokens"), input},
        {QStringLiteral("cached_input_tokens"), qMin(cached, input)},
        {QStringLiteral("output_tokens"), output},
        {QStringLiteral("provider"), QString::fromLatin1(kGeminiId)},
    };
}

QJsonObject parseAntigravityEnvelope(const QByteArray &raw) {
    const QByteArray trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return {};
    const QList<QByteArray> lines = trimmed.split('\n');
    for (qsizetype i = lines.size() - 1; i >= 0; --i) {
        const QByteArray line = lines.at(i).trimmed();
        if (!line.startsWith('{'))
            continue;
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            continue;
        const QJsonObject obj = doc.object();
        if (obj.value(QStringLiteral("event")).toString() == QStringLiteral("result")
                && obj.value(QStringLiteral("result")).isObject()) {
            return obj.value(QStringLiteral("result")).toObject();
        }
    }
    const QJsonObject fallback = parseLastJsonObject(trimmed);
    if (fallback.value(QStringLiteral("event")).toString() == QStringLiteral("result")
            && fallback.value(QStringLiteral("result")).isObject()) {
        return fallback.value(QStringLiteral("result")).toObject();
    }
    return fallback;
}

QJsonObject extractAntigravityUsage(const QJsonObject &root) {
    const QJsonObject usage = root.value(QStringLiteral("usage")).toObject();
    if (usage.isEmpty())
        return {};
    const qint64 input = qMax<qint64>(0, usage.value(QStringLiteral("input_tokens")).toInteger(0));
    const qint64 cached = qMax<qint64>(0, usage.value(QStringLiteral("cache_read_tokens")).toInteger(
        usage.value(QStringLiteral("cached_input_tokens")).toInteger(0)));
    const qint64 output = qMax<qint64>(0, usage.value(QStringLiteral("output_tokens")).toInteger(0));
    if (input <= 0 && cached <= 0 && output <= 0)
        return {};
    return QJsonObject{
        {QStringLiteral("input_tokens"), input},
        {QStringLiteral("cached_input_tokens"), qMin(cached, input)},
        {QStringLiteral("output_tokens"), output},
        {QStringLiteral("provider"), QString::fromLatin1(kAntigravityId)},
    };
}

QVariantMap makeModelEntry(const QString &id, const QString &label, bool isDefault = false) {
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("label"), label},
        {QStringLiteral("default"), isDefault},
    };
}

QVariantMap makeEffortEntry(const QString &id, const QString &description) {
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("description"), description},
    };
}

} // namespace

QString AgentProvider::defaultProviderId() {
    return QString::fromLatin1(kCodexId);
}

QString AgentProvider::normalizeProviderId(const QString &providerId) {
    const QString lowered = providerId.trimmed().toLower();
    if (lowered.isEmpty() || lowered == QLatin1String(kCodexId) || lowered == QStringLiteral("openai"))
        return QString::fromLatin1(kCodexId);
    if (lowered == QLatin1String(kClaudeId) || lowered == QStringLiteral("anthropic")
        || lowered == QStringLiteral("claude-code"))
        return QString::fromLatin1(kClaudeId);
    if (lowered == QLatin1String(kGeminiId) || lowered == QStringLiteral("google")
        || lowered == QStringLiteral("gemini-cli"))
        return QString::fromLatin1(kGeminiId);
    if (lowered == QLatin1String(kAntigravityId) || lowered == QStringLiteral("agy")
        || lowered == QStringLiteral("google-antigravity"))
        return QString::fromLatin1(kAntigravityId);
    if (lowered == QLatin1String(kOpenAiApiId) || lowered == QStringLiteral("openai_api"))
        return QString::fromLatin1(kOpenAiApiId);
    if (lowered == QLatin1String(kAnthropicApiId) || lowered == QStringLiteral("anthropic_api"))
        return QString::fromLatin1(kAnthropicApiId);
    if (lowered == QLatin1String(kGeminiApiId) || lowered == QStringLiteral("gemini_api"))
        return QString::fromLatin1(kGeminiApiId);
    return {};
}

bool AgentProvider::isKnownProvider(const QString &providerId) {
    const QString lowered = providerId.trimmed().toLower();
    return lowered == QLatin1String(kCodexId)
        || lowered == QLatin1String(kClaudeId)
        || lowered == QLatin1String(kGeminiId)
        || lowered == QLatin1String(kAntigravityId)
        || lowered == QLatin1String(kOpenAiApiId)
        || lowered == QLatin1String(kAnthropicApiId)
        || lowered == QLatin1String(kGeminiApiId);
}

bool AgentProvider::isHttpProvider(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    return id == QLatin1String(kOpenAiApiId)
        || id == QLatin1String(kAnthropicApiId)
        || id == QLatin1String(kGeminiApiId);
}

QStringList AgentProvider::cliProviderIds() {
    return {
        QString::fromLatin1(kCodexId),
        QString::fromLatin1(kClaudeId),
        QString::fromLatin1(kGeminiId),
        QString::fromLatin1(kAntigravityId),
    };
}

QStringList AgentProvider::httpProviderIds() {
    return {
        QString::fromLatin1(kOpenAiApiId),
        QString::fromLatin1(kAnthropicApiId),
        QString::fromLatin1(kGeminiApiId),
    };
}

QStringList AgentProvider::providerIds() {
    QStringList ids = cliProviderIds();
    ids.append(httpProviderIds());
    return ids;
}

QString AgentProvider::displayName(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kClaudeId))
        return AgentProviderRegistry::tr("Claude Code");
    if (id == QLatin1String(kGeminiId))
        return AgentProviderRegistry::tr("Gemini CLI");
    if (id == QLatin1String(kAntigravityId))
        return AgentProviderRegistry::tr("Antigravity CLI");
    if (id == QLatin1String(kOpenAiApiId))
        return AgentProviderRegistry::tr("OpenAI-compatible API");
    if (id == QLatin1String(kAnthropicApiId))
        return AgentProviderRegistry::tr("Anthropic API");
    if (id == QLatin1String(kGeminiApiId))
        return AgentProviderRegistry::tr("Gemini API");
    return AgentProviderRegistry::tr("OpenAI Codex");
}

QString AgentProvider::shortName(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kClaudeId))
        return QStringLiteral("Claude");
    if (id == QLatin1String(kGeminiId))
        return QStringLiteral("Gemini");
    if (id == QLatin1String(kAntigravityId))
        return QStringLiteral("Antigravity");
    if (id == QLatin1String(kOpenAiApiId))
        return QStringLiteral("OpenAI API");
    if (id == QLatin1String(kAnthropicApiId))
        return QStringLiteral("Anthropic API");
    if (id == QLatin1String(kGeminiApiId))
        return QStringLiteral("Gemini API");
    return QStringLiteral("Codex");
}

QString AgentProvider::binaryName(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (isHttpProvider(id))
        return {};
    if (id == QLatin1String(kClaudeId))
        return QStringLiteral("claude");
    if (id == QLatin1String(kGeminiId))
        return QStringLiteral("gemini");
    if (id == QLatin1String(kAntigravityId))
        return QStringLiteral("agy");
    return QStringLiteral("codex");
}

QString AgentProvider::loginHint(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kClaudeId))
        return AgentProviderRegistry::tr("Uses your local Claude Code CLI login (claude).");
    if (id == QLatin1String(kGeminiId))
        return AgentProviderRegistry::tr("Uses your local Gemini CLI login (gemini).");
    if (id == QLatin1String(kAntigravityId))
        return AgentProviderRegistry::tr("Uses your local Antigravity CLI login (agy).");
    if (id == QLatin1String(kOpenAiApiId))
        return AgentProviderRegistry::tr("Connect directly to OpenAI, OpenRouter, Ollama, LM Studio, or another OpenAI-compatible endpoint.");
    if (id == QLatin1String(kAnthropicApiId))
        return AgentProviderRegistry::tr("Connect directly to the Anthropic Messages API with an API key.");
    if (id == QLatin1String(kGeminiApiId))
        return AgentProviderRegistry::tr("Connect directly to the Gemini REST API with an API key.");
    return AgentProviderRegistry::tr("Uses your local Codex CLI login (codex).");
}

QString AgentProvider::defaultHttpEndpoint(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kOpenAiApiId))
        return QStringLiteral("https://api.openai.com/v1/chat/completions");
    if (id == QLatin1String(kAnthropicApiId))
        return QStringLiteral("https://api.anthropic.com/v1/messages");
    if (id == QLatin1String(kGeminiApiId))
        return QStringLiteral("https://generativelanguage.googleapis.com/v1beta");
    return {};
}

QString AgentProvider::defaultHttpModel(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kOpenAiApiId))
        return QStringLiteral("gpt-4o-mini");
    if (id == QLatin1String(kAnthropicApiId))
        return QStringLiteral("claude-sonnet-4-6");
    if (id == QLatin1String(kGeminiApiId))
        return QStringLiteral("gemini-2.5-flash");
    return {};
}

bool AgentProvider::isLoopbackHost(const QString &host) {
    QString normalized = host.trimmed().toLower();
    if (normalized.startsWith(QLatin1Char('[')) && normalized.endsWith(QLatin1Char(']')))
        normalized = normalized.mid(1, normalized.size() - 2);
    if (normalized.isEmpty())
        return false;
    if (normalized == QStringLiteral("localhost"))
        return true;
    QHostAddress addr;
    return addr.setAddress(normalized) && addr.isLoopback();
}

bool AgentProvider::isValidHttpEndpoint(const QString &endpointUrl, QString *errorOut) {
    const QString trimmed = endpointUrl.trimmed();
    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty()) {
        if (errorOut)
            *errorOut = AgentProviderRegistry::tr("Enter a valid endpoint URL starting with https:// (or http:// for localhost).");
        return false;
    }
    if (!url.userInfo().isEmpty()) {
        if (errorOut)
            *errorOut = AgentProviderRegistry::tr("Endpoint URL must not include embedded credentials.");
        return false;
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("https"))
        return true;
    if (scheme == QStringLiteral("http")) {
        if (isLoopbackHost(url.host()))
            return true;
        if (errorOut)
            *errorOut = AgentProviderRegistry::tr("Plain http:// endpoints are only allowed for localhost or loopback addresses. Use https:// for remote hosts.");
        return false;
    }
    if (errorOut)
        *errorOut = AgentProviderRegistry::tr("Endpoint URL must use https:// (or http:// for localhost).");
    return false;
}

bool AgentProvider::requiresApiKeyForEndpoint(const QString &providerId, const QString &endpointUrl) {
    if (!isHttpProvider(providerId))
        return false;
    const QUrl url(endpointUrl.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty())
        return true;
    return !isLoopbackHost(url.host());
}

bool AgentProvider::supportsLiveWebSearch(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    return !id.isEmpty() && !isHttpProvider(id);
}

bool AgentProvider::supportsModelDiscovery(const QString &providerId) {
    return normalizeProviderId(providerId) == QLatin1String(kCodexId);
}

bool AgentProvider::supportsEffort(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    return id == QLatin1String(kCodexId)
        || id == QLatin1String(kClaudeId)
        || id == QLatin1String(kAntigravityId);
}

bool AgentProvider::supportsJsonSchema(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    return id == QLatin1String(kCodexId)
        || id == QLatin1String(kClaudeId)
        || id == QLatin1String(kAntigravityId);
}

static QStringList providerPaths() {
    auto paths = qEnvironmentVariable("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts);
#ifdef Q_OS_MACOS
    // Respect intentionally isolated paths that omit the system tools.
    if (!paths.isEmpty() && !paths.contains("/usr/bin") && !paths.contains("/bin"))
        return paths;
    const auto home = qEnvironmentVariable("HOME", QDir::homePath());
    paths << "/opt/homebrew/bin" << "/usr/local/bin"
          << home + "/.local/bin" << home + "/.npm-global/bin" << home + "/.cargo/bin";
    paths.removeDuplicates();
#endif
    return paths;
}

QString AgentProvider::resolveExecutable(const QString &command) {
    if (command.contains('/')) {
        const QFileInfo file(command);
        return file.isFile() && file.isExecutable() ? file.absoluteFilePath() : QString();
    }
    return QStandardPaths::findExecutable(command, providerPaths());
}

bool AgentProvider::isInstalled(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id.isEmpty() || isHttpProvider(id))
        return false;
    return !resolveExecutable(binaryName(id)).isEmpty();
}

QVariantList AgentProvider::curatedModelsForProvider(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kClaudeId)) {
        return {
            makeModelEntry(QStringLiteral("sonnet"), QStringLiteral("Claude Sonnet (latest)"), true),
            makeModelEntry(QStringLiteral("opus"), QStringLiteral("Claude Opus (latest)")),
            makeModelEntry(QStringLiteral("haiku"), QStringLiteral("Claude Haiku (latest)")),
            makeModelEntry(QStringLiteral("claude-sonnet-4-6"), QStringLiteral("claude-sonnet-4-6")),
            makeModelEntry(QStringLiteral("claude-opus-4-6"), QStringLiteral("claude-opus-4-6")),
            makeModelEntry(QStringLiteral("claude-haiku-4-5"), QStringLiteral("claude-haiku-4-5")),
        };
    }
    if (id == QLatin1String(kGeminiId)) {
        return {
            makeModelEntry(QStringLiteral("gemini-2.5-pro"), QStringLiteral("Gemini 2.5 Pro"), true),
            makeModelEntry(QStringLiteral("gemini-2.5-flash"), QStringLiteral("Gemini 2.5 Flash")),
            makeModelEntry(QStringLiteral("gemini-2.5-flash-lite"), QStringLiteral("Gemini 2.5 Flash-Lite")),
            makeModelEntry(QStringLiteral("auto"), QStringLiteral("Gemini CLI auto")),
        };
    }
    if (id == QLatin1String(kAntigravityId)) {
        return {
            makeModelEntry(QStringLiteral("gemini-4-neon-medium"), QStringLiteral("Gemini 4 Neon (Medium)"), true),
            makeModelEntry(QStringLiteral("gemini-4-neon-high"), QStringLiteral("Gemini 4 Neon (High)")),
            makeModelEntry(QStringLiteral("gemini-4-neon-xhigh"), QStringLiteral("Gemini 4 Neon (XHigh)")),
            makeModelEntry(QStringLiteral("gemini-4-neon-low"), QStringLiteral("Gemini 4 Neon (Low)")),
            makeModelEntry(QStringLiteral("gemini-4-hydrogen-medium"), QStringLiteral("Gemini 4 Hydrogen (Medium)")),
            makeModelEntry(QStringLiteral("gemini-4-hydrogen-high"), QStringLiteral("Gemini 4 Hydrogen (High)")),
            makeModelEntry(QStringLiteral("gemini-4-hydrogen-low"), QStringLiteral("Gemini 4 Hydrogen (Low)")),
            makeModelEntry(QStringLiteral("gemini-4-carbon-medium"), QStringLiteral("Gemini 4 Carbon (Medium)")),
            makeModelEntry(QStringLiteral("gemini-4-carbon-high"), QStringLiteral("Gemini 4 Carbon (High)")),
            makeModelEntry(QStringLiteral("gemini-pro-orchestrator-neon"), QStringLiteral("Orchestrator (Neon)")),
            makeModelEntry(QStringLiteral("claude-sonnet-5-5-medium"), QStringLiteral("Claude Sonnet 5.5 (Medium)")),
            makeModelEntry(QStringLiteral("claude-opus-5-5-medium"), QStringLiteral("Claude Opus 5.5 (Medium)")),
        };
    }
    if (id == QLatin1String(kOpenAiApiId)) {
        return {
            makeModelEntry(QStringLiteral("gpt-4o-mini"), QStringLiteral("GPT-4o mini"), true),
            makeModelEntry(QStringLiteral("gpt-4o"), QStringLiteral("GPT-4o")),
            makeModelEntry(QStringLiteral("gpt-4.1"), QStringLiteral("GPT-4.1")),
            makeModelEntry(QStringLiteral("o4-mini"), QStringLiteral("o4-mini")),
            makeModelEntry(QStringLiteral("llama3.2"), QStringLiteral("Llama 3.2 (Ollama)")),
        };
    }
    if (id == QLatin1String(kAnthropicApiId)) {
        return {
            makeModelEntry(QStringLiteral("claude-sonnet-4-6"), QStringLiteral("Claude Sonnet 4.6"), true),
            makeModelEntry(QStringLiteral("claude-opus-4-6"), QStringLiteral("Claude Opus 4.6")),
            makeModelEntry(QStringLiteral("claude-haiku-4-5"), QStringLiteral("Claude Haiku 4.5")),
        };
    }
    if (id == QLatin1String(kGeminiApiId)) {
        return {
            makeModelEntry(QStringLiteral("gemini-2.5-flash"), QStringLiteral("Gemini 2.5 Flash"), true),
            makeModelEntry(QStringLiteral("gemini-2.5-pro"), QStringLiteral("Gemini 2.5 Pro")),
            makeModelEntry(QStringLiteral("gemini-2.5-flash-lite"), QStringLiteral("Gemini 2.5 Flash-Lite")),
        };
    }
    return {};
}

QVariantList AgentProvider::supportedEffortsForProvider(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kClaudeId)) {
        return {
            makeEffortEntry(QStringLiteral("low"), AgentProviderRegistry::tr("Faster responses with lighter reasoning")),
            makeEffortEntry(QStringLiteral("medium"), AgentProviderRegistry::tr("Balanced reasoning depth")),
            makeEffortEntry(QStringLiteral("high"), AgentProviderRegistry::tr("Deeper reasoning for complex tasks")),
        };
    }
    if (id == QLatin1String(kAntigravityId)) {
        return {
            makeEffortEntry(QStringLiteral("low"), AgentProviderRegistry::tr("Faster responses with lighter reasoning")),
            makeEffortEntry(QStringLiteral("medium"), AgentProviderRegistry::tr("Balanced reasoning depth")),
            makeEffortEntry(QStringLiteral("high"), AgentProviderRegistry::tr("Deeper reasoning for complex tasks")),
            makeEffortEntry(QStringLiteral("xhigh"), AgentProviderRegistry::tr("Maximum reasoning depth for difficult tasks")),
        };
    }
    if (id == QLatin1String(kCodexId)) {
        return {
            makeEffortEntry(QStringLiteral("minimal"), QString()),
            makeEffortEntry(QStringLiteral("low"), QString()),
            makeEffortEntry(QStringLiteral("medium"), QString()),
            makeEffortEntry(QStringLiteral("high"), QString()),
            makeEffortEntry(QStringLiteral("xhigh"), QString()),
        };
    }
    return {};
}

QVariantMap AgentProvider::providerInfo(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id.isEmpty())
        return {};
    const bool http = isHttpProvider(id);
    const QString defaultEndpoint = defaultHttpEndpoint(id);
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), displayName(id)},
        {QStringLiteral("shortName"), shortName(id)},
        {QStringLiteral("binary"), binaryName(id)},
        {QStringLiteral("isHttp"), http},
        {QStringLiteral("installed"), isInstalled(id)},
        {QStringLiteral("loginHint"), loginHint(id)},
        {QStringLiteral("endpoint"), defaultEndpoint},
        {QStringLiteral("defaultEndpoint"), defaultEndpoint},
        {QStringLiteral("model"), defaultHttpModel(id)},
        {QStringLiteral("defaultModel"), defaultHttpModel(id)},
        {QStringLiteral("hasApiKey"), false},
        {QStringLiteral("requiresApiKey"), http ? requiresApiKeyForEndpoint(id, defaultEndpoint) : false},
        {QStringLiteral("supportsLiveWebSearch"), supportsLiveWebSearch(id)},
        {QStringLiteral("supportsModelDiscovery"), supportsModelDiscovery(id)},
        {QStringLiteral("supportsEffort"), supportsEffort(id)},
        {QStringLiteral("supportsJsonSchema"), supportsJsonSchema(id)},
        {QStringLiteral("curatedModels"), curatedModelsForProvider(id)},
        {QStringLiteral("supportedEfforts"), supportedEffortsForProvider(id)},
    };
}

QVariantList AgentProvider::availableProviders() {
    QVariantList list;
    for (const QString &id : providerIds())
        list.append(providerInfo(id));
    return list;
}

QProcessEnvironment AgentProvider::sanitizedEnvironment() {
    // Build a minimal allowlisted environment so CLI children never inherit ambient API keys,
    // ANTHROPIC_AUTH_TOKEN, AWS/Bedrock credentials, Google ADC/Vertex credentials, or stray
    // shell secrets. Each CLI authenticates strictly via its own local CLI login state.
    static const QSet<QString> kAllowedKeys{
        QStringLiteral("PATH"),
        QStringLiteral("HOME"),
        QStringLiteral("USER"),
        QStringLiteral("LOGNAME"),
        QStringLiteral("SHELL"),
        QStringLiteral("TERM"),
        QStringLiteral("COLORTERM"),
        QStringLiteral("NO_COLOR"),
        QStringLiteral("LANG"),
        QStringLiteral("LANGUAGE"),
        QStringLiteral("TZ"),
        QStringLiteral("TMPDIR"),
        QStringLiteral("TEMP"),
        QStringLiteral("TMP"),
        QStringLiteral("DISPLAY"),
        QStringLiteral("WAYLAND_DISPLAY"),
        QStringLiteral("DBUS_SESSION_BUS_ADDRESS"),
        QStringLiteral("XAUTHORITY"),
        QStringLiteral("HTTP_PROXY"),
        QStringLiteral("HTTPS_PROXY"),
        QStringLiteral("NO_PROXY"),
        QStringLiteral("ALL_PROXY"),
        QStringLiteral("http_proxy"),
        QStringLiteral("https_proxy"),
        QStringLiteral("no_proxy"),
        QStringLiteral("all_proxy"),
        QStringLiteral("SSL_CERT_FILE"),
        QStringLiteral("SSL_CERT_DIR"),
        QStringLiteral("NODE_EXTRA_CA_CERTS"),
        QStringLiteral("REQUESTS_CA_BUNDLE"),
        QStringLiteral("CURL_CA_BUNDLE"),
        QStringLiteral("NODE_OPTIONS"),
        QStringLiteral("NVM_DIR"),
        QStringLiteral("SSH_AUTH_SOCK"),
        QStringLiteral("GNUPGHOME"),
        QStringLiteral("PWD"),
        QStringLiteral("SHLVL"),
    };
    static const QStringList kAllowedPrefixes{
        QStringLiteral("LC_"),
        QStringLiteral("XDG_"),
        QStringLiteral("WAYPOINT_ARGV_"),
        QStringLiteral("WAYPOINT_CATALOG_"),
    };

    const QProcessEnvironment ambient = QProcessEnvironment::systemEnvironment();
    QProcessEnvironment clean;
    for (const QString &key : ambient.keys()) {
        bool allowed = kAllowedKeys.contains(key);
        if (!allowed) {
            for (const QString &prefix : kAllowedPrefixes) {
                if (key.startsWith(prefix)) {
                    allowed = true;
                    break;
                }
            }
        }
        if (allowed)
            clean.insert(key, ambient.value(key));
    }
#ifdef Q_OS_MACOS
    // Script launchers also need to find their interpreter via /usr/bin/env.
    clean.insert("PATH", providerPaths().join(QDir::listSeparator()));
#endif
    return clean;
}

bool AgentProvider::codexConfigPresent() {
    const auto home = qEnvironmentVariable("HOME");
    return home.isEmpty() || QFileInfo::exists(home + "/.codex/config.toml");
}

QStringList AgentProvider::codexServerArguments() {
    return {"app-server", "--listen", "stdio://", "-c", "model_provider=\"openai\"",
            "-c", "sandbox_mode=\"read-only\"", "-c", "mcp_servers={}",
            "-c", "web_search=\"disabled\"", "-c", "features.hooks=false",
            "--disable", "plugins", "--disable", "shell_tool"};
}

AgentProvider::Invocation AgentProvider::prepareInvocation(const QString &providerId, const QString &prompt,
                                                           const QByteArray &schemaBytes, const QString &schemaFilePath,
                                                           const QString &replyFilePath, bool research,
                                                           const QString &model, const QString &effort) {
    Invocation inv;
    const QString id = normalizeProviderId(providerId);
    if (id.isEmpty()) {
        inv.error = AgentProviderRegistry::tr("Unknown AI provider.");
        return inv;
    }

    inv.providerId = id;
    inv.program = binaryName(id);
    inv.environment = sanitizedEnvironment();
    inv.timeoutMs = research ? 240000 : 120000;

    if (id == QLatin1String(kCodexId)) {
        inv.replyFilePath = replyFilePath;
        inv.stdinPayload = prompt.toUtf8();
        inv.arguments = {
            QStringLiteral("exec"),
            QStringLiteral("--ephemeral"),
            QStringLiteral("--ignore-user-config"),
            QStringLiteral("--json"),
            QStringLiteral("--skip-git-repo-check"),
            QStringLiteral("--sandbox"),
            QStringLiteral("read-only"),
            QStringLiteral("--disable"),
            QStringLiteral("shell_tool"),
            QStringLiteral("--disable"),
            QStringLiteral("plugins"),
            QStringLiteral("-c"),
            research ? QStringLiteral("web_search=\"live\"") : QStringLiteral("web_search=\"disabled\""),
        };
        if (!model.isEmpty())
            inv.arguments << QStringLiteral("--model") << model;
        if (!effort.isEmpty())
            inv.arguments << QStringLiteral("-c") << QStringLiteral("model_reasoning_effort=\"%1\"").arg(effort);
        inv.arguments << QStringLiteral("--output-schema") << schemaFilePath
                      << QStringLiteral("--output-last-message") << replyFilePath
                      << QStringLiteral("-");
        inv.valid = true;
        return inv;
    }

    const QByteArray compactSchema = QJsonDocument::fromJson(schemaBytes).toJson(QJsonDocument::Compact);

    if (id == QLatin1String(kClaudeId)) {
        inv.stdinPayload = prompt.toUtf8();
        inv.arguments = {
            QStringLiteral("-p"),
            QStringLiteral("--output-format"),
            QStringLiteral("json"),
            QStringLiteral("--no-session-persistence"),
            QStringLiteral("--disable-slash-commands"),
            QStringLiteral("--no-chrome"),
            QStringLiteral("--strict-mcp-config"),
            QStringLiteral("--json-schema"),
            QString::fromUtf8(compactSchema),
            QStringLiteral("--tools"),
            research ? QStringLiteral("WebSearch") : QString(),
        };
        if (research)
            inv.arguments << QStringLiteral("--allowedTools") << QStringLiteral("WebSearch");
        if (!model.isEmpty())
            inv.arguments << QStringLiteral("--model") << model;
        if (effort == QStringLiteral("low") || effort == QStringLiteral("medium") || effort == QStringLiteral("high"))
            inv.arguments << QStringLiteral("--effort") << effort;
        inv.valid = true;
        return inv;
    }

    if (id == QLatin1String(kGeminiId)) {
        const QString fullPrompt = prompt
            + QStringLiteral("\n\nReturn ONLY a single valid JSON object conforming to this JSON Schema "
                             "(no markdown fences, no extra prose):\n")
            + QString::fromUtf8(compactSchema) + QLatin1Char('\n');
        inv.stdinPayload = fullPrompt.toUtf8();
        inv.arguments = {
            QStringLiteral("--output-format"),
            QStringLiteral("json"),
        };
        if (!model.isEmpty())
            inv.arguments << QStringLiteral("--model") << model;
        inv.arguments << QStringLiteral("-p")
                      << QStringLiteral("Follow the instructions on stdin and return only a single valid JSON object matching the provided schema.");
        inv.valid = true;
        return inv;
    }

    if (id == QLatin1String(kAntigravityId)) {
        const QJsonObject userEvent{
            {QStringLiteral("event"), QStringLiteral("user")},
            {QStringLiteral("message"), QJsonObject{
                {QStringLiteral("content"), prompt},
            }},
        };
        inv.stdinPayload = QJsonDocument(userEvent).toJson(QJsonDocument::Compact) + '\n';
        inv.arguments = {
            QStringLiteral("--input-format"),
            QStringLiteral("stream-json"),
            QStringLiteral("--output-format"),
            QStringLiteral("stream-json"),
            QStringLiteral("--disable-slash-commands"),
            QStringLiteral("--sandbox"),
            QStringLiteral("--json-schema"),
            schemaFilePath,
        };
        if (!model.isEmpty())
            inv.arguments << QStringLiteral("--model") << model;
        if (effort == QStringLiteral("low") || effort == QStringLiteral("medium")
                || effort == QStringLiteral("high") || effort == QStringLiteral("xhigh"))
            inv.arguments << QStringLiteral("--effort") << effort;
        inv.valid = true;
        return inv;
    }

    inv.error = AgentProviderRegistry::tr("Unknown AI provider.");
    return inv;
}

QJsonObject AgentProvider::extractJsonObjectFromText(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return {};

    auto tryParse = [](const QString &candidate) -> QJsonObject {
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(candidate.toUtf8(), &err);
        if (err.error == QJsonParseError::NoError && doc.isObject())
            return doc.object();
        return {};
    };

    if (const QJsonObject direct = tryParse(trimmed); !direct.isEmpty())
        return direct;

    // Strip fenced markdown blocks like ```json ... ```
    static const QRegularExpression fenceRe(
        QStringLiteral("```(?:json)?\\s*([\\s\\S]*?)\\s*```"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator it = fenceRe.globalMatch(trimmed);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        if (const QJsonObject parsed = tryParse(match.captured(1).trimmed()); !parsed.isEmpty())
            return parsed;
    }

    // Fallback: locate the outermost balanced JSON object.
    const qsizetype firstBrace = trimmed.indexOf(QLatin1Char('{'));
    const qsizetype lastBrace = trimmed.lastIndexOf(QLatin1Char('}'));
    if (firstBrace >= 0 && lastBrace > firstBrace) {
        if (const QJsonObject sliced = tryParse(trimmed.mid(firstBrace, lastBrace - firstBrace + 1)); !sliced.isEmpty())
            return sliced;
    }

    return {};
}

AgentProvider::ParsedReply AgentProvider::parseStdoutReply(const QString &providerId, const QByteArray &stdoutData) {
    ParsedReply parsed;
    const QString id = normalizeProviderId(providerId);
    const QJsonObject root = parseLastJsonObject(stdoutData);
    if (root.isEmpty()) {
        parsed.error = unreadableReplyMessage(id);
        return parsed;
    }

    if (id == QLatin1String(kClaudeId)) {
        parsed.usage = extractClaudeUsage(root);
        if (root.value(QStringLiteral("is_error")).toBool()) {
            const QString detail = root.value(QStringLiteral("result")).toString().trimmed();
            parsed.error = detail.isEmpty() ? failureErrorMessage(id) : detail.left(400);
            return parsed;
        }
        if (root.value(QStringLiteral("structured_output")).isObject()) {
            parsed.reply = root.value(QStringLiteral("structured_output")).toObject();
        } else if (root.value(QStringLiteral("result")).isObject()) {
            parsed.reply = root.value(QStringLiteral("result")).toObject();
        } else if (root.value(QStringLiteral("result")).isString()) {
            parsed.reply = extractJsonObjectFromText(root.value(QStringLiteral("result")).toString());
        } else if (root.value(QStringLiteral("answer")).isString()) {
            parsed.reply = root;
        }
        parsed.ok = !parsed.reply.isEmpty();
        if (!parsed.ok)
            parsed.error = unreadableReplyMessage(id);
        return parsed;
    }

    if (id == QLatin1String(kGeminiId)) {
        parsed.usage = extractGeminiUsage(root);
        if (root.contains(QStringLiteral("error")) && !root.value(QStringLiteral("error")).isNull()) {
            const QJsonValue errVal = root.value(QStringLiteral("error"));
            QString detail;
            if (errVal.isString())
                detail = errVal.toString().trimmed();
            else if (errVal.isObject())
                detail = errVal.toObject().value(QStringLiteral("message")).toString().trimmed();
            parsed.error = detail.isEmpty() ? failureErrorMessage(id) : detail.left(400);
            return parsed;
        }
        if (root.value(QStringLiteral("response")).isObject()) {
            parsed.reply = root.value(QStringLiteral("response")).toObject();
        } else if (root.value(QStringLiteral("response")).isString()) {
            parsed.reply = extractJsonObjectFromText(root.value(QStringLiteral("response")).toString());
        } else if (root.value(QStringLiteral("answer")).isString()) {
            parsed.reply = root;
        }
        parsed.ok = !parsed.reply.isEmpty();
        if (!parsed.ok)
            parsed.error = unreadableReplyMessage(id);
        return parsed;
    }

    if (id == QLatin1String(kAntigravityId)) {
        const QJsonObject envelope = parseAntigravityEnvelope(stdoutData);
        if (envelope.isEmpty()) {
            parsed.error = unreadableReplyMessage(id);
            return parsed;
        }
        parsed.usage = extractAntigravityUsage(envelope);
        const QString statusStr = envelope.value(QStringLiteral("status")).toString().trimmed();
        const QString errStr = envelope.value(QStringLiteral("error")).toString().trimmed();
        if (statusStr.compare(QStringLiteral("ERROR"), Qt::CaseInsensitive) == 0 || !errStr.isEmpty()) {
            parsed.error = errStr.isEmpty() ? failureErrorMessage(id) : errStr.left(400);
            return parsed;
        }
        if (envelope.value(QStringLiteral("structured_output")).isObject()) {
            parsed.reply = envelope.value(QStringLiteral("structured_output")).toObject();
        } else if (envelope.value(QStringLiteral("response")).isObject()) {
            parsed.reply = envelope.value(QStringLiteral("response")).toObject();
        } else if (envelope.value(QStringLiteral("response")).isString()) {
            parsed.reply = extractJsonObjectFromText(envelope.value(QStringLiteral("response")).toString());
        } else if (envelope.value(QStringLiteral("result")).isObject()) {
            parsed.reply = envelope.value(QStringLiteral("result")).toObject();
        } else if (envelope.value(QStringLiteral("result")).isString()) {
            parsed.reply = extractJsonObjectFromText(envelope.value(QStringLiteral("result")).toString());
        } else if (envelope.value(QStringLiteral("answer")).isString()) {
            parsed.reply = envelope;
        }
        parsed.ok = !parsed.reply.isEmpty();
        if (!parsed.ok)
            parsed.error = unreadableReplyMessage(id);
        return parsed;
    }

    parsed.error = unreadableReplyMessage(id);
    return parsed;
}

AgentProvider::ParsedReply AgentProvider::parseHttpReply(const QString &providerId, const QByteArray &body) {
    ParsedReply parsed;
    const QString id = normalizeProviderId(providerId);
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(body.trimmed(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        parsed.error = unreadableReplyMessage(id);
        return parsed;
    }
    const QJsonObject root = doc.object();

    if (id == QLatin1String(kOpenAiApiId)) {
        if (root.value(QStringLiteral("error")).isObject()) {
            const QString msg = root.value(QStringLiteral("error")).toObject()
                .value(QStringLiteral("message")).toString().trimmed();
            parsed.error = msg.isEmpty() ? failureErrorMessage(id) : msg.left(400);
            return parsed;
        }
        const QJsonObject usage = root.value(QStringLiteral("usage")).toObject();
        if (!usage.isEmpty()) {
            const qint64 prompt = qMax<qint64>(0, usage.value(QStringLiteral("prompt_tokens")).toInteger(0));
            const qint64 completion = qMax<qint64>(0, usage.value(QStringLiteral("completion_tokens")).toInteger(0));
            const qint64 cached = qMax<qint64>(0, usage.value(QStringLiteral("prompt_tokens_details")).toObject()
                .value(QStringLiteral("cached_tokens")).toInteger(0));
            if (prompt > 0 || completion > 0 || cached > 0) {
                parsed.usage = QJsonObject{
                    {QStringLiteral("input_tokens"), prompt},
                    {QStringLiteral("cached_input_tokens"), qMin(cached, prompt)},
                    {QStringLiteral("output_tokens"), completion},
                    {QStringLiteral("provider"), id},
                };
            }
        }
        const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
        if (!choices.isEmpty()) {
            const QJsonObject message = choices.first().toObject().value(QStringLiteral("message")).toObject();
            QString text;
            const QJsonValue contentVal = message.value(QStringLiteral("content"));
            if (contentVal.isString()) {
                text = contentVal.toString();
            } else if (contentVal.isArray()) {
                QStringList parts;
                for (const QJsonValue &part : contentVal.toArray()) {
                    const QString chunk = part.toObject().value(QStringLiteral("text")).toString();
                    if (!chunk.isEmpty())
                        parts.append(chunk);
                }
                text = parts.join(QLatin1Char('\n'));
            }
            parsed.reply = parseOrWrapHttpText(text);
        }
        parsed.ok = !parsed.reply.isEmpty();
        if (!parsed.ok)
            parsed.error = unreadableReplyMessage(id);
        return parsed;
    }

    if (id == QLatin1String(kAnthropicApiId)) {
        if (root.value(QStringLiteral("type")).toString() == QStringLiteral("error")
                || root.value(QStringLiteral("error")).isObject()) {
            const QString msg = root.value(QStringLiteral("error")).toObject()
                .value(QStringLiteral("message")).toString().trimmed();
            parsed.error = msg.isEmpty() ? failureErrorMessage(id) : msg.left(400);
            return parsed;
        }
        const QJsonObject usage = root.value(QStringLiteral("usage")).toObject();
        if (!usage.isEmpty()) {
            const qint64 input = qMax<qint64>(0, usage.value(QStringLiteral("input_tokens")).toInteger(0));
            const qint64 cached = qMax<qint64>(0, usage.value(QStringLiteral("cache_read_input_tokens")).toInteger(0));
            const qint64 output = qMax<qint64>(0, usage.value(QStringLiteral("output_tokens")).toInteger(0));
            if (input > 0 || cached > 0 || output > 0) {
                parsed.usage = QJsonObject{
                    {QStringLiteral("input_tokens"), input + cached},
                    {QStringLiteral("cached_input_tokens"), cached},
                    {QStringLiteral("output_tokens"), output},
                    {QStringLiteral("provider"), id},
                };
            }
        }
        QStringList textBlocks;
        for (const QJsonValue &blockVal : root.value(QStringLiteral("content")).toArray()) {
            const QJsonObject block = blockVal.toObject();
            if (block.value(QStringLiteral("type")).toString() == QStringLiteral("text")) {
                const QString chunk = block.value(QStringLiteral("text")).toString();
                if (!chunk.isEmpty())
                    textBlocks.append(chunk);
            }
        }
        parsed.reply = parseOrWrapHttpText(textBlocks.join(QLatin1Char('\n')));
        parsed.ok = !parsed.reply.isEmpty();
        if (!parsed.ok)
            parsed.error = unreadableReplyMessage(id);
        return parsed;
    }

    if (id == QLatin1String(kGeminiApiId)) {
        if (root.value(QStringLiteral("error")).isObject()) {
            const QString msg = root.value(QStringLiteral("error")).toObject()
                .value(QStringLiteral("message")).toString().trimmed();
            parsed.error = msg.isEmpty() ? failureErrorMessage(id) : msg.left(400);
            return parsed;
        }
        const QJsonObject usage = root.value(QStringLiteral("usageMetadata")).toObject();
        if (!usage.isEmpty()) {
            const qint64 prompt = qMax<qint64>(0, usage.value(QStringLiteral("promptTokenCount")).toInteger(0));
            const qint64 cached = qMax<qint64>(0, usage.value(QStringLiteral("cachedContentTokenCount")).toInteger(0));
            const qint64 candidates = qMax<qint64>(0, usage.value(QStringLiteral("candidatesTokenCount")).toInteger(0));
            if (prompt > 0 || cached > 0 || candidates > 0) {
                parsed.usage = QJsonObject{
                    {QStringLiteral("input_tokens"), prompt},
                    {QStringLiteral("cached_input_tokens"), qMin(cached, prompt)},
                    {QStringLiteral("output_tokens"), candidates},
                    {QStringLiteral("provider"), id},
                };
            }
        }
        const QJsonArray candidates = root.value(QStringLiteral("candidates")).toArray();
        if (!candidates.isEmpty()) {
            const QJsonArray parts = candidates.first().toObject()
                .value(QStringLiteral("content")).toObject()
                .value(QStringLiteral("parts")).toArray();
            QStringList textParts;
            for (const QJsonValue &partVal : parts) {
                const QString chunk = partVal.toObject().value(QStringLiteral("text")).toString();
                if (!chunk.isEmpty())
                    textParts.append(chunk);
            }
            parsed.reply = parseOrWrapHttpText(textParts.join(QLatin1Char('\n')));
        }
        parsed.ok = !parsed.reply.isEmpty();
        if (!parsed.ok)
            parsed.error = unreadableReplyMessage(id);
        return parsed;
    }

    parsed.error = unreadableReplyMessage(id);
    return parsed;
}

QString AgentProvider::startErrorMessage(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kClaudeId))
        return AgentProviderRegistry::tr("Could not start Claude Code. Check that claude is on PATH.");
    if (id == QLatin1String(kGeminiId))
        return AgentProviderRegistry::tr("Could not start Gemini CLI. Check that gemini is on PATH.");
    if (id == QLatin1String(kAntigravityId))
        return AgentProviderRegistry::tr("Could not start Antigravity CLI. Check that agy is on PATH.");
    if (isHttpProvider(id))
        return AgentProviderRegistry::tr("Could not connect to %1. Check your endpoint URL and API key.").arg(displayName(id));
    return AgentProviderRegistry::tr("Could not start Codex. Check that codex is on PATH.");
}

QString AgentProvider::failureErrorMessage(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kClaudeId))
        return AgentProviderRegistry::tr("Claude Code could not finish. Check your connection and claude login status.");
    if (id == QLatin1String(kGeminiId))
        return AgentProviderRegistry::tr("Gemini CLI could not finish. Check your connection and gemini login status.");
    if (id == QLatin1String(kAntigravityId))
        return AgentProviderRegistry::tr("Antigravity CLI could not finish. Check your connection and agy login status.");
    if (isHttpProvider(id))
        return AgentProviderRegistry::tr("%1 could not finish. Check your endpoint URL, model ID, and API key.").arg(displayName(id));
    return AgentProviderRegistry::tr("Codex could not finish. Check your connection and codex login status.");
}

QString AgentProvider::unreadableReplyMessage(const QString &providerId) {
    const QString id = normalizeProviderId(providerId);
    if (id == QLatin1String(kClaudeId))
        return AgentProviderRegistry::tr("Claude Code returned an unreadable reply.");
    if (id == QLatin1String(kGeminiId))
        return AgentProviderRegistry::tr("Gemini CLI returned an unreadable reply.");
    if (id == QLatin1String(kAntigravityId))
        return AgentProviderRegistry::tr("Antigravity CLI returned an unreadable reply.");
    if (isHttpProvider(id))
        return AgentProviderRegistry::tr("%1 returned an unreadable reply.").arg(displayName(id));
    return AgentProviderRegistry::tr("Codex returned an unreadable reply.");
}

AgentProviderRegistry::AgentProviderRegistry(const QString &profileDirectory, bool privateMode, QObject *parent)
    : QObject(parent),
      m_privateMode(privateMode),
      m_activeProvider(AgentProvider::defaultProviderId()) {
    if (!profileDirectory.trimmed().isEmpty()) {
        m_settingsPath = QDir(profileDirectory).filePath(QStringLiteral("providers.ini"));
        m_secretsPath = QDir(profileDirectory).filePath(QStringLiteral("provider-secrets.ini"));
    }
    loadFromDisk();
    loadSecretsFromDisk();
    rebuildCachedProviders();
}

void AgentProviderRegistry::loadFromDisk() {
    m_activeProvider = AgentProvider::defaultProviderId();
    m_configured = false;
    m_setupDeferred = false;
    m_httpConfigs.clear();
    if (m_settingsPath.isEmpty() || !QFileInfo::exists(m_settingsPath))
        return;

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    const QString saved = AgentProvider::normalizeProviderId(
        settings.value(QStringLiteral("activeProvider")).toString());
    if (!saved.isEmpty())
        m_activeProvider = saved;
    m_configured = settings.value(QStringLiteral("configured"), false).toBool();
    m_setupDeferred = !m_configured && settings.value(QStringLiteral("setupDeferred"), false).toBool();
    m_allowCodexSessionConfig = !m_privateMode && settings.value("allowCodexSessionConfig", false).toBool();

    for (const QString &id : AgentProvider::httpProviderIds()) {
        const QString prefix = QStringLiteral("http/") + id + QLatin1Char('/');
        const QString endpoint = settings.value(prefix + QStringLiteral("endpoint")).toString().trimmed();
        const QString model = settings.value(prefix + QStringLiteral("model")).toString().trimmed();
        const bool isConf = settings.value(prefix + QStringLiteral("configured"), false).toBool();
        if (!endpoint.isEmpty() || !model.isEmpty() || isConf) {
            HttpProviderEntry entry;
            if (!endpoint.isEmpty() && AgentProvider::isValidHttpEndpoint(endpoint))
                entry.endpoint = endpoint;
            const auto normModel = normalizeModelOptions({{QStringLiteral("model"), model}});
            entry.model = normModel.value(QStringLiteral("model")).toString();
            entry.configured = isConf;
            m_httpConfigs.insert(id, entry);
        }
    }
}

void AgentProviderRegistry::loadSecretsFromDisk() {
    m_httpApiKeys.clear();
    if (m_secretsPath.isEmpty() || !QFileInfo::exists(m_secretsPath))
        return;

    QFile file(m_secretsPath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (const QByteArray &rawLine : lines) {
        const QByteArray line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith('[') || line.startsWith('#') || line.startsWith(';'))
            continue;
        const qsizetype eq = line.indexOf('=');
        if (eq <= 0)
            continue;
        const QString id = AgentProvider::normalizeProviderId(QString::fromUtf8(line.left(eq)));
        if (!AgentProvider::isHttpProvider(id))
            continue;
        const QByteArray decoded = QByteArray::fromBase64(line.mid(eq + 1).trimmed());
        const QString key = QString::fromUtf8(decoded).trimmed();
        if (!key.isEmpty())
            m_httpApiKeys.insert(id, key);
    }
}

void AgentProviderRegistry::persist() const {
    if (m_privateMode || m_settingsPath.isEmpty())
        return;
    const QFileInfo info(m_settingsPath);
    QDir().mkpath(info.absolutePath());
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("activeProvider"), m_activeProvider);
    settings.setValue(QStringLiteral("configured"), m_configured);
    settings.setValue(QStringLiteral("setupDeferred"), m_setupDeferred);
    settings.setValue("allowCodexSessionConfig", m_allowCodexSessionConfig);
    for (const QString &id : AgentProvider::httpProviderIds()) {
        const QString prefix = QStringLiteral("http/") + id + QLatin1Char('/');
        if (m_httpConfigs.contains(id)) {
            const HttpProviderEntry &entry = m_httpConfigs.value(id);
            if (!entry.endpoint.isEmpty())
                settings.setValue(prefix + QStringLiteral("endpoint"), entry.endpoint);
            else
                settings.remove(prefix + QStringLiteral("endpoint"));
            if (!entry.model.isEmpty())
                settings.setValue(prefix + QStringLiteral("model"), entry.model);
            else
                settings.remove(prefix + QStringLiteral("model"));
            settings.setValue(prefix + QStringLiteral("configured"), entry.configured);
        } else {
            settings.remove(prefix + QStringLiteral("endpoint"));
            settings.remove(prefix + QStringLiteral("model"));
            settings.remove(prefix + QStringLiteral("configured"));
        }
    }
    settings.sync();
}

void AgentProviderRegistry::persistSecrets() const {
    if (m_privateMode || m_secretsPath.isEmpty())
        return;
    if (m_httpApiKeys.isEmpty()) {
        QFile::remove(m_secretsPath);
        return;
    }
    const QFileInfo info(m_secretsPath);
    QDir().mkpath(info.absolutePath());
    QFile file(m_secretsPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QByteArray out = "[keys]\n";
    for (const QString &id : AgentProvider::httpProviderIds()) {
        const QString key = m_httpApiKeys.value(id).trimmed();
        if (!key.isEmpty())
            out += id.toUtf8() + '=' + key.toUtf8().toBase64() + '\n';
    }
    file.write(out);
    file.flush();
    file.close();
    QFile::setPermissions(m_secretsPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

bool AgentProviderRegistry::isHttpProviderReady(const QString &providerId) const {
    const QString id = AgentProvider::normalizeProviderId(providerId);
    if (!AgentProvider::isHttpProvider(id))
        return false;
    const HttpProviderEntry entry = m_httpConfigs.value(id);
    const QString endpoint = entry.endpoint.isEmpty() ? AgentProvider::defaultHttpEndpoint(id) : entry.endpoint;
    if (!AgentProvider::isValidHttpEndpoint(endpoint))
        return false;
    const bool hasKey = !m_httpApiKeys.value(id).trimmed().isEmpty();
    if (AgentProvider::requiresApiKeyForEndpoint(id, endpoint))
        return hasKey;
    return entry.configured || hasKey;
}

void AgentProviderRegistry::rebuildCachedProviders() {
    QVariantList list;
    for (const QString &id : AgentProvider::providerIds()) {
        QVariantMap info = AgentProvider::providerInfo(id);
        if (AgentProvider::isHttpProvider(id)) {
            const HttpProviderEntry entry = m_httpConfigs.value(id);
            const QString endpoint = entry.endpoint.isEmpty() ? AgentProvider::defaultHttpEndpoint(id) : entry.endpoint;
            const QString model = entry.model.isEmpty() ? AgentProvider::defaultHttpModel(id) : entry.model;
            const bool hasKey = !m_httpApiKeys.value(id).trimmed().isEmpty();
            const bool requiresKey = AgentProvider::requiresApiKeyForEndpoint(id, endpoint);
            const bool ready = isHttpProviderReady(id);
            info[QStringLiteral("installed")] = ready;
            info[QStringLiteral("endpoint")] = endpoint;
            info[QStringLiteral("model")] = model;
            info[QStringLiteral("hasApiKey")] = hasKey;
            info[QStringLiteral("requiresApiKey")] = requiresKey;
            info[QStringLiteral("curatedModels")] = modelsForProvider(id);
        }
        list.append(info);
    }
    m_cachedProviders = list;
}

AgentProviderRegistry::HttpCredentials AgentProviderRegistry::resolveHttpCredentials(
        const QString &providerId, const QString &modelOverride) const {
    HttpCredentials creds;
    const QString id = AgentProvider::normalizeProviderId(providerId);
    if (!AgentProvider::isHttpProvider(id)) {
        creds.error = tr("The selected AI provider is not an HTTP API provider.");
        return creds;
    }
    const HttpProviderEntry entry = m_httpConfigs.value(id);
    const QString endpoint = entry.endpoint.isEmpty() ? AgentProvider::defaultHttpEndpoint(id) : entry.endpoint;
    QString urlError;
    if (!AgentProvider::isValidHttpEndpoint(endpoint, &urlError)) {
        creds.error = urlError;
        return creds;
    }
    const QString apiKey = m_httpApiKeys.value(id).trimmed();
    if (AgentProvider::requiresApiKeyForEndpoint(id, endpoint) && apiKey.isEmpty()) {
        creds.error = tr("%1 requires an API key for %2. Add one in AI provider settings.")
            .arg(AgentProvider::displayName(id), endpoint);
        return creds;
    }
    QString model = modelOverride.trimmed();
    if (model.isEmpty())
        model = entry.model.trimmed();
    if (model.isEmpty())
        model = AgentProvider::defaultHttpModel(id);

    creds.endpoint = endpoint;
    creds.model = model;
    creds.apiKey = apiKey;
    creds.valid = true;
    return creds;
}

bool AgentProviderRegistry::configureHttpProvider(const QString &providerId, const QString &endpointUrl,
                                                  const QString &modelId, const QString &apiKey,
                                                  bool clearApiKey) {
    const QString id = AgentProvider::normalizeProviderId(providerId);
    if (!AgentProvider::isHttpProvider(id)) {
        m_httpConfigError = tr("Unknown HTTP API provider.");
        emit changed();
        return false;
    }

    const QString effectiveEndpoint = endpointUrl.trimmed().isEmpty()
        ? AgentProvider::defaultHttpEndpoint(id)
        : endpointUrl.trimmed();
    QString urlError;
    if (!AgentProvider::isValidHttpEndpoint(effectiveEndpoint, &urlError)) {
        m_httpConfigError = urlError;
        emit changed();
        return false;
    }

    const QString rawModel = modelId.trimmed();
    QString validatedModel;
    if (!rawModel.isEmpty()) {
        const auto norm = normalizeModelOptions({{QStringLiteral("model"), rawModel}});
        validatedModel = norm.value(QStringLiteral("model")).toString();
        if (validatedModel.isEmpty()) {
            m_httpConfigError = tr("Enter a valid model ID (letters, digits, '.', '_', ':', '/', or '-').");
            emit changed();
            return false;
        }
    }

    HttpProviderEntry entry = m_httpConfigs.value(id);
    entry.endpoint = effectiveEndpoint;
    entry.model = validatedModel.isEmpty() ? AgentProvider::defaultHttpModel(id) : validatedModel;
    entry.configured = true;
    m_httpConfigs.insert(id, entry);

    if (clearApiKey) {
        m_httpApiKeys.remove(id);
    } else if (!apiKey.trimmed().isEmpty()) {
        m_httpApiKeys.insert(id, apiKey.trimmed());
    }

    m_httpConfigError.clear();
    persist();
    persistSecrets();
    rebuildCachedProviders();
    emit changed();
    return true;
}

QVariantMap AgentProviderRegistry::httpProviderConfig(const QString &providerId) const {
    const QString id = AgentProvider::normalizeProviderId(providerId);
    if (!AgentProvider::isHttpProvider(id))
        return {};
    const HttpProviderEntry entry = m_httpConfigs.value(id);
    const QString endpoint = entry.endpoint.isEmpty() ? AgentProvider::defaultHttpEndpoint(id) : entry.endpoint;
    const QString model = entry.model.isEmpty() ? AgentProvider::defaultHttpModel(id) : entry.model;
    const bool hasKey = !m_httpApiKeys.value(id).trimmed().isEmpty();
    const bool requiresKey = AgentProvider::requiresApiKeyForEndpoint(id, endpoint);
    return {
        {QStringLiteral("endpoint"), endpoint},
        {QStringLiteral("model"), model},
        {QStringLiteral("hasApiKey"), hasKey},
        {QStringLiteral("requiresApiKey"), requiresKey},
        {QStringLiteral("configured"), isHttpProviderReady(id)},
    };
}

bool AgentProviderRegistry::clearHttpApiKey(const QString &providerId) {
    const QString id = AgentProvider::normalizeProviderId(providerId);
    if (!AgentProvider::isHttpProvider(id))
        return false;
    m_httpApiKeys.remove(id);
    m_httpConfigError.clear();
    persistSecrets();
    rebuildCachedProviders();
    emit changed();
    return true;
}

QVariantList AgentProviderRegistry::providers() const {
    return m_cachedProviders;
}

QString AgentProviderRegistry::activeProvider() const {
    return m_activeProvider;
}

QString AgentProviderRegistry::activeProviderName() const {
    return AgentProvider::displayName(m_activeProvider);
}

bool AgentProviderRegistry::configured() const {
    return m_configured;
}

void AgentProviderRegistry::setAllowCodexSessionConfig(bool allowed) {
    if (m_privateMode || m_allowCodexSessionConfig == allowed)
        return;
    m_allowCodexSessionConfig = allowed;
    persist();
    emit changed();
}

bool AgentProviderRegistry::needsOnboarding() const {
    return !m_configured && !m_setupDeferred && !m_privateMode;
}

bool AgentProviderRegistry::shouldAutoPromptOnboarding() const {
    return needsOnboarding() && !QStandardPaths::isTestModeEnabled();
}

bool AgentProviderRegistry::privateMode() const {
    return m_privateMode;
}

void AgentProviderRegistry::refreshAvailability() {
    rebuildCachedProviders();
    emit changed();
}

bool AgentProviderRegistry::setActiveProvider(const QString &providerId) {
    const QString normalized = AgentProvider::normalizeProviderId(providerId);
    if (normalized.isEmpty())
        return false;
    const bool hadChange = (m_activeProvider != normalized) || !m_configured;
    m_activeProvider = normalized;
    m_configured = true;
    m_setupDeferred = false;
    if (hadChange) {
        persist();
        emit changed();
    }
    return true;
}

bool AgentProviderRegistry::deferSetup() {
    if (!needsOnboarding())
        return false;
    m_setupDeferred = true;
    persist();
    emit changed();
    return true;
}

bool AgentProviderRegistry::completeOnboarding(const QString &providerId) {
    const QString id = AgentProvider::normalizeProviderId(providerId);
    if (id.isEmpty()) {
        refreshAvailability();
        return false;
    }
    if (AgentProvider::isHttpProvider(id)) {
        if (!isHttpProviderReady(id)) {
            refreshAvailability();
            return false;
        }
        return setActiveProvider(id);
    }
    // Re-check the executable in case it disappeared while the picker was open.
    if (!AgentProvider::isInstalled(id)) {
        refreshAvailability();
        return false;
    }
    return setActiveProvider(id);
}

QVariantMap AgentProviderRegistry::providerDetails(const QString &providerId) const {
    const QString id = AgentProvider::normalizeProviderId(providerId);
    for (const QVariant &item : m_cachedProviders) {
        const QVariantMap map = item.toMap();
        if (map.value(QStringLiteral("id")).toString() == id)
            return map;
    }
    return AgentProvider::providerInfo(id);
}

QVariantList AgentProviderRegistry::modelsForProvider(const QString &providerId) const {
    const QString id = AgentProvider::normalizeProviderId(providerId);
    QVariantList models = AgentProvider::curatedModelsForProvider(id);
    if (AgentProvider::isHttpProvider(id)) {
        const QString customModel = m_httpConfigs.value(id).model.trimmed();
        if (!customModel.isEmpty()) {
            bool found = false;
            for (const QVariant &entry : models) {
                if (entry.toMap().value(QStringLiteral("id")).toString() == customModel) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                for (QVariant &entry : models) {
                    QVariantMap map = entry.toMap();
                    map[QStringLiteral("default")] = false;
                    entry = map;
                }
                models.prepend(makeModelEntry(customModel, customModel, true));
            }
        }
    }
    return models;
}

QVariantList AgentProviderRegistry::effortsForProvider(const QString &providerId) const {
    return AgentProvider::supportedEffortsForProvider(providerId);
}

void AgentProviderRegistry::reset() {
    m_allowCodexSessionConfig = false;
    m_activeProvider = AgentProvider::defaultProviderId();
    m_configured = false;
    m_setupDeferred = false;
    m_httpConfigError.clear();
    m_httpConfigs.clear();
    m_httpApiKeys.clear();
    if (!m_privateMode) {
        if (!m_settingsPath.isEmpty())
            QFile::remove(m_settingsPath);
        if (!m_secretsPath.isEmpty())
            QFile::remove(m_secretsPath);
    }
    rebuildCachedProviders();
    emit changed();
}
