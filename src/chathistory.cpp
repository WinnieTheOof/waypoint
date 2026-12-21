#include "chathistory.h"
#include "agentprovider.h"
#include "workspace.h"
#include "resulttable.h"

#include <QDateTime>
#include <QFile>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace {
QString threadKey(const QString &id) {
    return "threads/" + id;
}

bool validId(const QString &id) {
    const auto uuid = QUuid::fromString(id);
    return !uuid.isNull() && id == uuid.toString(QUuid::WithoutBraces);
}

QVariantMap withMetadataDefaults(QVariantMap entry) {
    if (entry.isEmpty())
        return entry;
    entry["companion"] = entry.value("companion").toString();
    QString provider = entry.value("provider").toString().trimmed();
    if (provider.isEmpty() && !entry.value("turns").toList().isEmpty())
        provider = AgentProvider::defaultProviderId();
    entry["provider"] = provider;
    entry["unread"] = entry.value("unread").toBool();
    entry["routine"] = entry.value("routine").toBool();
    entry["routineId"] = entry.value("routineId").toString();
    return entry;
}
}

ChatHistory::ChatHistory(const QString &path, bool enabled, QObject *parent)
    : QObject(parent), settings(path, QSettings::IniFormat), enabled(enabled) {}

QString ChatHistory::selected() const {
    return enabled ? settings.value("selected").toString() : QString();
}

int ChatHistory::unreadCount() const {
    if (!enabled)
        return 0;
    int count = 0;
    for (const auto &key : settings.allKeys()) {
        if (!key.startsWith("threads/"))
            continue;
        const auto entry = settings.value(key).toMap();
        if (!entry.value("archived").toBool() && entry.value("unread").toBool())
            ++count;
    }
    return count;
}

QVariantMap ChatHistory::chat(const QString &id) const {
    if (!enabled || !validId(id))
        return {};
    return withMetadataDefaults(settings.value(threadKey(id)).toMap());
}

QVariantMap ChatHistory::activeChat() const {
    const auto id = selected();
    return id.isEmpty() ? QVariantMap{} : chat(id);
}

QVariantList ChatHistory::search(const QString &query, bool archived, bool transcriptsOnly) const {
    return searchFiltered(query, archived, transcriptsOnly, {}, false, false);
}

QVariantList ChatHistory::searchFiltered(const QString &query, bool archived, bool transcriptsOnly,
                                         const QString &companionFilter, bool unreadOnly, bool routinesOnly) const {
    QVariantList matches;
    if (!enabled)
        return matches;

    const auto text = query.trimmed();
    const auto wantedCompanion = companionFilter.simplified();
    for (const auto &key : settings.allKeys()) {
        if (!key.startsWith("threads/"))
            continue;
        const auto entry = settings.value(key).toMap();
        if (entry.value("archived").toBool() != archived)
            continue;
        const auto companion = entry.value("companion").toString();
        const bool unread = entry.value("unread").toBool();
        const bool routine = entry.value("routine").toBool();
        const auto routineId = entry.value("routineId").toString();
        if (!wantedCompanion.isEmpty() && companion != wantedCompanion)
            continue;
        if (unreadOnly && !unread)
            continue;
        if (routinesOnly && !routine)
            continue;
        const auto title = entry.value("title").toString();
        const bool titleMatches = text.isEmpty() || title.contains(text, Qt::CaseInsensitive);
        if (transcriptsOnly && (!titleMatches || entry.value("turns").toList().isEmpty()))
            continue;
        if (!titleMatches && !entry.value("draft").toString().contains(text, Qt::CaseInsensitive)) {
            const auto turns = entry.value("turns").toList();
            if (std::none_of(turns.cbegin(), turns.cend(), [&text](const QVariant &turn) {
                    const auto message = turn.toMap();
                    return message.value("text").toString().contains(text, Qt::CaseInsensitive)
                        || ResultTable::markdown(message.value("table").toMap(), {}).contains(text, Qt::CaseInsensitive);
                }))
                continue;
        }
        QString provider = entry.value("provider").toString().trimmed();
        if (provider.isEmpty() && !entry.value("turns").toList().isEmpty())
            provider = AgentProvider::defaultProviderId();
        matches.append(QVariantMap{
            {"id", entry.value("id")}, {"title", title}, {"pinned", entry.value("pinned").toBool()},
            {"updated", entry.value("updated")}, {"companion", companion},
            {"provider", provider}, {"unread", unread},
            {"routine", routine}, {"routineId", routineId}
        });
    }
    std::sort(matches.begin(), matches.end(), [&text, transcriptsOnly](const QVariant &left, const QVariant &right) {
        const auto a = left.toMap();
        const auto b = right.toMap();
        if (transcriptsOnly && !text.isEmpty()) {
            const bool aStartsWithQuery = a.value("title").toString().startsWith(text, Qt::CaseInsensitive);
            const bool bStartsWithQuery = b.value("title").toString().startsWith(text, Qt::CaseInsensitive);
            if (aStartsWithQuery != bStartsWithQuery)
                return aStartsWithQuery;
        }
        if (a.value("pinned") != b.value("pinned"))
            return a.value("pinned").toBool();
        if (a.value("updated") != b.value("updated"))
            return a.value("updated").toLongLong() > b.value("updated").toLongLong();
        return a.value("id").toString() < b.value("id").toString();
    });
    return matches;
}

QVariantMap ChatHistory::editableChat(const QString &id, const QString &firstText) const {
    if (!enabled)
        return {};
    if (id.isEmpty())
        return {{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"title", firstText.simplified().left(100)},
                {"turns", QVariantList{}}, {"draft", QString()}, {"archived", false}, {"pinned", false},
                {"companion", QString()}, {"unread", false}, {"routine", false}, {"routineId", QString()}};
    const auto entry = chat(id);
    return entry.value("archived").toBool() ? QVariantMap{} : entry;
}

bool ChatHistory::select(const QString &id) {
    if (!enabled)
        return false;
    QVariantMap entry;
    if (!id.isEmpty()) {
        entry = chat(id);
        if (entry.isEmpty() || entry.value("archived").toBool())
            return false;
    }
    const bool clearUnread = !entry.isEmpty() && entry.value("unread").toBool();
    if (selected() == id && !clearUnread)
        return true;
    settings.setValue("selected", id);
    if (clearUnread) {
        entry["unread"] = false;
        settings.setValue(threadKey(id), entry);
    }
    return sync();
}

QString ChatHistory::createChat() {
    const auto entry = editableChat({}, tr("Untitled chat"));
    return !entry.isEmpty() && save(entry) ? entry.value("id").toString() : QString();
}

QString ChatHistory::saveDraft(const QString &id, const QString &draft) {
    if (id.isEmpty() && draft.trimmed().isEmpty())
        return {};
    auto entry = editableChat(id, draft);
    if (entry.isEmpty())
        return {};
    if (entry.value("draft").toString() == draft)
        return id;
    entry["draft"] = draft.left(4000);
    if (!entry.value("named").toBool() && entry.value("turns").toList().isEmpty() && !draft.trimmed().isEmpty())
        entry["title"] = draft.simplified().left(100);
    return save(entry) ? entry.value("id").toString() : QString();
}

QString ChatHistory::saveQueue(const QString &id, const QVariantList &queue, const QString &draft) {
    QVariantList saved;
    for (const auto &item : queue) {
        const auto request = item.toMap();
        const auto text = request.value("text").toString().trimmed().left(4000);
        const auto mode = request.value("mode").toString();
        if (text.isEmpty() || !QStringList{"auto", "ask", "research", "delegate", "operate"}.contains(mode))
            continue;
        const bool usesPage = !request.value("pageUrl").toString().isEmpty() && (mode == "operate" || mode == "delegate");
        const bool reviewPage = request.value("reviewPage").toBool() || usesPage
            || !request.value("visiblePages").toList().isEmpty();
        QVariantList sources;
        const auto attachments = request.value("sources").toList();
        for (const auto &attachment : attachments.sliced(0, qMin<qsizetype>(attachments.size(), 4))) {
            const auto source = attachment.toMap();
            QVariantMap savedSource{
                {"name", source.value("name").toString().left(200)}, {"page", source.value("page").toString().left(4000)},
                {"text", source.value("text").toString().left(12000)}
            };
            if (source.value("workspaceContext").toBool())
                savedSource["workspaceContext"] = true;
            sources.append(savedSource);
        }
        saved.append(QVariantMap{{"text", text}, {"mode", mode}, {"sources", sources}, {"reviewPage", reviewPage},
                                 {"includePage", request.value("includePage").toBool()},
                                 {"browserPermissions", Workspace::normalizeBrowserPermissions(
                                     request.value("browserPermissions").toMap())},
                                 {"useMemory", request.value("useMemory").toBool()},
                                 {"memoryOwner", request.value("memoryOwner").toString().left(60)},
                                 {"instructions", request.value("instructions").toString().left(4000)}});
    }

    if (id.isEmpty() && saved.isEmpty() && draft.trimmed().isEmpty())
        return {};
    const auto title = !draft.trimmed().isEmpty() || saved.isEmpty()
        ? draft : saved.first().toMap().value("text").toString();
    auto entry = editableChat(id, title);
    if (entry.isEmpty())
        return {};
    if (entry.value("queue").toList() == saved && entry.value("draft").toString() == draft)
        return id;
    entry["queue"] = saved;
    entry["draft"] = draft.left(4000);
    return save(entry) ? entry.value("id").toString() : QString();
}

bool ChatHistory::saveReadingPosition(const QString &id, bool expanded, double fraction, int turnCount) {
    if (!enabled || !validId(id) || !std::isfinite(fraction) || turnCount < 1)
        return false;
    auto entry = editableChat(id, {});
    if (entry.value("turns").toList().size() != turnCount)
        return false;
    // Reading a reply must not reorder recent conversations or clear unread markers.
    entry["expandedReplies"] = expanded;
    entry["readingFraction"] = std::clamp(fraction, 0.0, 1.0);
    settings.setValue(threadKey(id), entry);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QString ChatHistory::appendExchange(const QString &id, const QString &question, const QString &answer,
                                    const QString &draft, const QVariantMap &table) {
    if (question.trimmed().isEmpty() || answer.trimmed().isEmpty())
        return {};
    auto entry = editableChat(id, question);
    if (entry.isEmpty())
        return {};
    auto turns = entry.value("turns").toList();
    if (turns.isEmpty() && !entry.value("named").toBool())
        entry["title"] = question.simplified().left(100);
    turns.append(QVariantMap{{"role", "user"}, {"text", question.left(4000)}});
    QVariantMap reply{{"role", "assistant"}, {"text", answer.left(32000)}};
    if (const auto normalized = ResultTable::normalize(table); !normalized.isEmpty())
        reply["table"] = normalized;
    turns.append(reply);
    entry["turns"] = turns;
    entry.remove("readingFraction");
    entry["draft"] = draft.left(4000);
    return save(entry) ? entry.value("id").toString() : QString();
}

bool ChatHistory::updateTurnTable(const QString &id, int turnIndex, const QVariantMap &table) {
    if (!enabled || id.isEmpty() || turnIndex < 0)
        return false;
    auto entry = editableChat(id, {});
    if (entry.isEmpty())
        return false;
    auto turns = entry.value("turns").toList();
    if (turnIndex >= turns.size())
        return false;
    const auto normalized = ResultTable::normalize(table);
    if (normalized.isEmpty())
        return false;
    auto turn = turns.at(turnIndex).toMap();
    if (turn.isEmpty())
        return false;
    turn["table"] = normalized;
    turns[turnIndex] = turn;
    entry["turns"] = turns;
    return save(entry);
}

bool ChatHistory::rename(const QString &id, const QString &title) {
    auto entry = chat(id);
    const auto name = title.simplified().left(100);
    if (entry.isEmpty() || name.isEmpty())
        return false;
    entry["title"] = name;
    entry["named"] = true;
    return save(entry);
}

bool ChatHistory::setArchived(const QString &id, bool archived) {
    auto entry = chat(id);
    if (entry.isEmpty())
        return false;
    if (archived && selected() == id)
        settings.remove("selected");
    entry["archived"] = archived;
    return save(entry);
}

bool ChatHistory::setPinned(const QString &id, bool pinned) {
    auto entry = chat(id);
    if (entry.isEmpty())
        return false;
    entry["pinned"] = pinned;
    return save(entry);
}

bool ChatHistory::setCompanion(const QString &id, const QString &companion) {
    auto entry = chat(id);
    if (entry.isEmpty())
        return false;
    const auto normalized = companion.simplified().left(60);
    if (entry.value("companion").toString() == normalized)
        return true;
    entry["companion"] = normalized;
    settings.setValue(threadKey(id), entry);
    return sync();
}

bool ChatHistory::setProvider(const QString &id, const QString &provider) {
    auto entry = chat(id);
    if (entry.isEmpty())
        return false;
    const auto normalized = provider.trimmed().isEmpty()
        ? QString()
        : AgentProvider::normalizeProviderId(provider);
    if (!provider.trimmed().isEmpty() && normalized.isEmpty())
        return false;
    if (entry.value("provider").toString() == normalized)
        return true;
    entry["provider"] = normalized;
    settings.setValue(threadKey(id), entry);
    return sync();
}

bool ChatHistory::setUnread(const QString &id, bool unread) {
    auto entry = chat(id);
    if (entry.isEmpty())
        return false;
    if (entry.value("unread").toBool() == unread)
        return true;
    entry["unread"] = unread;
    settings.setValue(threadKey(id), entry);
    return sync();
}

bool ChatHistory::markRoutine(const QString &id, const QString &routineId) {
    auto entry = chat(id);
    if (entry.isEmpty())
        return false;
    const auto normalizedId = routineId.trimmed().left(120);
    if (entry.value("routine").toBool() && entry.value("routineId").toString() == normalizedId)
        return true;
    entry["routine"] = true;
    entry["routineId"] = normalizedId;
    settings.setValue(threadKey(id), entry);
    return sync();
}

QStringList ChatHistory::companions() const {
    if (!enabled)
        return {};
    QSet<QString> names;
    for (const auto &key : settings.allKeys()) {
        if (!key.startsWith("threads/"))
            continue;
        const auto name = settings.value(key).toMap().value("companion").toString().trimmed();
        if (!name.isEmpty())
            names.insert(name);
    }
    QStringList list(names.cbegin(), names.cend());
    std::sort(list.begin(), list.end(), [](const QString &left, const QString &right) {
        const int cmp = left.compare(right, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : left < right;
    });
    return list;
}

bool ChatHistory::remove(const QString &id) {
    if (chat(id).isEmpty())
        return false;
    if (selected() == id)
        settings.remove("selected");
    settings.remove(threadKey(id));
    return sync();
}

void ChatHistory::reset() {
    if (!enabled)
        return;
    const QString path = settings.fileName();
    settings.clear();
    settings.sync();
    if (!path.isEmpty())
        QFile::remove(path);
    emit changed();
}

bool ChatHistory::save(const QVariantMap &entry) {
    auto updated = entry;
    updated["updated"] = QDateTime::currentMSecsSinceEpoch();
    settings.setValue(threadKey(entry.value("id").toString()), updated);
    return sync();
}

bool ChatHistory::sync() {
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;
    emit changed();
    return true;
}
