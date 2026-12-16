#include "chathistory.h"
#include "workspace.h"
#include "resulttable.h"

#include <QDateTime>
#include <QUuid>
#include <algorithm>

namespace {
QString threadKey(const QString &id) {
    return "threads/" + id;
}

bool validId(const QString &id) {
    const auto uuid = QUuid::fromString(id);
    return !uuid.isNull() && id == uuid.toString(QUuid::WithoutBraces);
}
}

ChatHistory::ChatHistory(const QString &path, bool enabled, QObject *parent)
    : QObject(parent), settings(path, QSettings::IniFormat), enabled(enabled) {}

QString ChatHistory::selected() const {
    return enabled ? settings.value("selected").toString() : QString();
}

QVariantMap ChatHistory::chat(const QString &id) const {
    if (!enabled || !validId(id))
        return {};
    return settings.value(threadKey(id)).toMap();
}

QVariantList ChatHistory::search(const QString &query, bool archived, bool transcriptsOnly) const {
    QVariantList matches;
    if (!enabled)
        return matches;

    const auto text = query.trimmed();
    for (const auto &key : settings.allKeys()) {
        if (!key.startsWith("threads/"))
            continue;
        const auto entry = settings.value(key).toMap();
        if (entry.value("archived").toBool() != archived)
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
        matches.append(QVariantMap{
            {"id", entry.value("id")}, {"title", title}, {"pinned", entry.value("pinned").toBool()},
            {"updated", entry.value("updated")}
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
                {"turns", QVariantList{}}, {"draft", QString()}, {"archived", false}, {"pinned", false}};
    const auto entry = chat(id);
    return entry.value("archived").toBool() ? QVariantMap{} : entry;
}

bool ChatHistory::select(const QString &id) {
    if (!enabled)
        return false;
    if (!id.isEmpty()) {
        const auto entry = chat(id);
        if (entry.isEmpty() || entry.value("archived").toBool())
            return false;
    }
    if (selected() == id)
        return true;
    settings.setValue("selected", id);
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
            sources.append(QVariantMap{
                {"name", source.value("name").toString().left(200)}, {"page", source.value("page").toString().left(4000)},
                {"text", source.value("text").toString().left(12000)}
            });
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
    entry["draft"] = draft.left(4000);
    return save(entry) ? entry.value("id").toString() : QString();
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

bool ChatHistory::remove(const QString &id) {
    if (chat(id).isEmpty())
        return false;
    if (selected() == id)
        settings.remove("selected");
    settings.remove(threadKey(id));
    return sync();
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
