#include "routinescheduler.h"
#include "agentprovider.h"
#include "chathistory.h"
#include "meetings.h"
#include "meetingcalendar.h"
#include "modelprefs.h"
#include "workspace.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>
#include <limits>

RoutineScheduler::RoutineScheduler(Workspace &store, const QString &path, bool active, QObject *parent)
    : QObject(parent), workspace(store), settings(path, QSettings::IniFormat), enabled(active) {
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &RoutineScheduler::runDue);
    const auto refresh = [this] {
        emit changed();
        if (currentId.isEmpty())
            arm();
    };
    connect(&research, &ResearchGroup::changed, this, refresh);
    connect(&synthesis, &Backend::changed, this, refresh);
    connect(&research, &ResearchGroup::failed, this, [this](const QString &message) {
        if (!currentId.isEmpty())
            finish("failed", message);
    });
    connect(&research, &ResearchGroup::ready, this, [this](const QJsonArray &reports) {
        const auto index = indexOf(currentId);
        if (index < 0)
            return;
        const auto row = entries[index].toMap();
        const auto question = row.value("question").toString();
        // The synthesis receives the same settings as both research workers.
        const auto modelOpts = row.value("run").toMap();
        const auto providerId = modelOpts.value("provider").toString();
        QJsonObject request{
            {"question", "Write a concise routine report from this supplied research. Cite sources, "
                         "mention uncertainty, and distinguish confirmed facts.\n\n" + question},
            {"sources", reports},
            {"user_instructions", row.value("instructions").toString()},
            {"provider", providerId}
        };
        if (const auto model = modelOpts.value("model").toString(); !model.isEmpty())
            request["model"] = model;
        if (const auto effort = modelOpts.value("effort").toString(); !effort.isEmpty())
            request["effort"] = effort;
        synthesis.askWithContext(request);
    });
    connect(&synthesis, &Backend::completed, this, [this] {
        if (!currentId.isEmpty())
            finish(synthesis.succeeded() ? "finished" : "failed", synthesis.answer());
    });

    if (enabled) {
        const auto recordUsage = [this](const QString &, const QString &, const QVariantMap &usage) {
            workspace.recordTokenUsage("routine", {}, usage);
        };
        connect(&research, &ResearchGroup::tokenUsage, this, recordUsage);
        connect(&synthesis, &Backend::tokenUsage, this, recordUsage);
        entries = settings.value("routines").toList();
        bool interrupted = false;
        for (auto &entry : entries) {
            auto row = entry.toMap();
            if (row.value("state") == "running") {
                // A crash can land between writing the journal and updating the schedule.
                const auto runId = row.value("run").toMap().value("runId").toString();
                const auto history = workspace.runs();
                const auto saved = std::find_if(history.cbegin(), history.cend(), [&](const QVariant &item) {
                    const auto run = item.toMap();
                    return !runId.isEmpty() && run.value("routineId") == row.value("id") && run.value("runId") == runId;
                });
                if (saved == history.cend()) {
                    row["state"] = "interrupted";
                    row["last"] = QDateTime::currentMSecsSinceEpoch();
                    workspace.recordRoutineRun(row, tr("Waypoint closed before this routine finished."));
                } else {
                    row["state"] = saved->toMap().value("state");
                    row["last"] = QDateTime::fromString(saved->toMap().value("date").toString(), Qt::ISODate)
                                      .toMSecsSinceEpoch();
                }
                row.remove("run");
                entry = row;
                interrupted = true;
            }
        }
        if (interrupted)
            persist();
        arm();
    }
}

qsizetype RoutineScheduler::indexOf(const QString &id) const {
    for (qsizetype i = 0; !id.isEmpty() && i < entries.size(); ++i)
        if (entries[i].toMap().value("id") == id)
            return i;
    return -1;
}

static bool validRoutine(const QString &name, const QString &question, int intervalMinutes) {
    return !name.trimmed().isEmpty() && !question.trimmed().isEmpty()
        && QList<int>{0, 60, 1440, 10080}.contains(intervalMinutes);
}

static void clearMatch(QVariantMap &row) {
    row.remove("pendingId");
    row.remove("matchedAt");
}

QVariantList RoutineScheduler::routines() const {
    auto result = entries;
    for (const auto &id : queuedAgents) {
        const auto index = indexOf(id);
        if (index >= 0) {
            auto row = entries[index].toMap();
            row["queued"] = true;
            result[index] = row;
        }
    }
    return result;
}

int RoutineScheduler::pendingCount() const {
    return std::count_if(entries.cbegin(), entries.cend(), [this](const QVariant &entry) {
        const auto row = entry.toMap();
        return row.contains("pendingId") && !queuedAgents.contains(row.value("id").toString());
    });
}

void RoutineScheduler::watchMeetings(Meetings &meetings) {
    if (!enabled)
        return;
    connect(&meetings, &Meetings::firstTranscript, this,
            [this, &meetings](const QString &id, const QString &title, const QString &text) {
        if (entries.isEmpty())
            return;
        matchEvent("meeting", id, title + "\n" + text);
        const auto tasks = meetings.tasks();
        for (const auto &entry : tasks) {
            const auto task = entry.toMap();
            if (task.value("meetingId") == id && !task.value("done").toBool())
                matchEvent("followUp", task.value("id").toString(), task.value("text").toString());
        }
    });
    connect(&meetings, &Meetings::taskAdded, this, [this](const QString &id, const QString &text) {
        matchEvent("task", id, text);
    });
    const auto prune = [this, &meetings] {
        if (queuedAgents.isEmpty() && !pendingCount())
            return;
        const auto previous = entries;
        for (auto &entry : entries) {
            auto row = entry.toMap();
            if (!row.contains("pendingId") || row.value("trigger") == "calendar")
                continue;
            const auto sources = row.value("trigger") == "meeting" ? meetings.entries() : meetings.tasks();
            const auto exists = std::any_of(sources.cbegin(), sources.cend(), [&](const QVariant &source) {
                const auto item = source.toMap();
                return item.value("id") == row.value("pendingId") && !item.value("done").toBool();
            });
            if (!exists) {
                queuedAgents.remove(row.value("id").toString());
                clearMatch(row);
                entry = row;
            }
        }
        if (previous != entries)
            persist(&previous);
    };
    connect(&meetings, &Meetings::changed, this, prune);
    prune();
}

void RoutineScheduler::watchCalendar(MeetingCalendar &calendar) {
    if (!enabled)
        return;
    connect(&calendar, &MeetingCalendar::approaching, this, [this](const QString &id, const QString &title) {
        matchEvent("calendar", id, title);
    });
    const auto prune = [this, &calendar] {
        if (calendar.busy())
            return;
        const auto previous = entries;
        const auto events = calendar.connected() ? calendar.events() : QVariantList{};
        for (auto &entry : entries) {
            auto row = entry.toMap();
            if (row.value("trigger") != "calendar" || !row.contains("pendingId"))
                continue;
            if (std::none_of(events.cbegin(), events.cend(), [&](const QVariant &event) {
                    return event.toMap().value("id") == row.value("pendingId");
                })) {
                clearMatch(row);
                entry = row;
            }
        }
        if (previous != entries)
            persist(&previous);
    };
    connect(&calendar, &MeetingCalendar::changed, this, prune);
    prune();
}

bool RoutineScheduler::saveAgent(const QString &id, const QString &name, const QString &question,
                                 const QString &trigger, const QString &keyword, bool automatic) {
    if (!enabled || !validRoutine(name, question, 0) || keyword.size() > 120 ||
        (trigger != "meeting" && trigger != "task" && trigger != "followUp" && trigger != "calendar") ||
        (trigger == "calendar" && automatic) ||
        (automatic && (!providerRegistry || !providerRegistry->configured() || providerRegistry->privateMode())))
        return false;
    const auto index = indexOf(id);
    if (id.isEmpty() ? entries.size() >= 40 :
        (index < 0 || currentId == id || !entries[index].toMap().contains("trigger")))
        return false;
    const auto previous = entries;
    auto row = index < 0 ? QVariantMap{{"id", QUuid::createUuid().toString(QUuid::Id128)},
                                     {"next", 0}, {"interval", 0}, {"paused", false}, {"state", "ready"}}
                         : entries[index].toMap();
    row["name"] = name.simplified().left(120);
    row["question"] = question.trimmed().left(4000);
    row["trigger"] = trigger;
    row["keyword"] = keyword.trimmed();
    row["autoProvider"] = automatic ? providerRegistry->activeProvider() : QString();
    // Saving a changed rule never grants it permission to process an older event.
    queuedAgents.remove(id);
    clearMatch(row);
    if (index < 0)
        entries.prepend(row);
    else
        entries[index] = row;
    return persist(&previous);
}

bool RoutineScheduler::canDispatch(const QVariantMap &row) const {
    return row.value("trigger") != "calendar"
        && providerRegistry && !providerRegistry->privateMode() && providerRegistry->configured()
        && !row.value("autoProvider").toString().isEmpty()
        && row.value("autoProvider").toString() == providerRegistry->activeProvider()
        && QDateTime::currentMSecsSinceEpoch() - row.value("lastAuto").toLongLong() >= 3600000;
}

void RoutineScheduler::matchEvent(const QString &trigger, const QString &sourceId, const QString &text) {
    if (!enabled || sourceId.isEmpty())
        return;
    const auto previous = entries;
    QSet<QString> dispatch;
    for (auto &entry : entries) {
        auto row = entry.toMap();
        if (row.value("trigger") != trigger || row.value("paused").toBool() || row.contains("pendingId")
            || !text.contains(row.value("keyword").toString(), Qt::CaseInsensitive))
            continue;
        // Only a reference and timestamp cross this boundary. Never interpolate source text into a prompt.
        row["pendingId"] = sourceId;
        row["matchedAt"] = QDateTime::currentMSecsSinceEpoch();
        entry = row;
        if (row.value("id") != currentId && canDispatch(row))
            dispatch.insert(row.value("id").toString());
    }
    if (previous != entries) {
        queuedAgents.unite(dispatch);
        if (!persist(&previous)) {
            queuedAgents.clear();
            emit changed();
        }
        arm();
    }
}

void RoutineScheduler::dismiss(const QString &id) {
    const auto index = indexOf(id);
    if (index < 0 || !entries[index].toMap().contains("pendingId"))
        return;
    const auto previous = entries;
    auto row = entries[index].toMap();
    queuedAgents.remove(id);
    clearMatch(row);
    entries[index] = row;
    persist(&previous);
}

bool RoutineScheduler::add(const QString &name, const QString &question, const QDateTime &first, int intervalMinutes) {
    if (!enabled || !validRoutine(name, question, intervalMinutes) || !first.isValid()
        || first <= QDateTime::currentDateTime() || entries.size() >= 40)
        return false;
    const auto previous = entries;
    entries.prepend(QVariantMap{
        {"id", QUuid::createUuid().toString(QUuid::Id128)}, {"name", name.simplified().left(120)},
        {"question", question.left(4000)}, {"instructions", workspace.instructions()},
        {"companion", workspace.selectedCompanion()},
        {"next", first.toMSecsSinceEpoch()}, {"interval", intervalMinutes},
        {"paused", false}, {"state", "ready"}
    });
    const bool saved = persist(&previous);
    arm();
    return saved;
}

bool RoutineScheduler::edit(const QString &id, const QString &name, const QString &question,
                            qint64 expectedNext, qint64 next, int intervalMinutes) {
    const auto index = indexOf(id);
    if (!enabled || index < 0 || currentId == id || !validRoutine(name, question, intervalMinutes))
        return false;

    // A scheduled run might have advanced while the editor was open.
    auto row = entries.at(index).toMap();
    if (row.contains("trigger") || expectedNext != row.value("next").toLongLong())
        return false;
    const bool stillInactive = next == expectedNext && (next == 0 || row.value("paused").toBool());
    if (next < 0 || (next <= QDateTime::currentMSecsSinceEpoch() && !stillInactive))
        return false;
    const auto previous = entries;
    row["name"] = name.simplified().left(120);
    row["question"] = question.left(4000);
    row["next"] = next;
    row["interval"] = intervalMinutes;
    entries[index] = row;
    const bool saved = persist(&previous);
    arm();
    return saved;
}

void RoutineScheduler::toggle(const QString &id) {
    const auto index = indexOf(id);
    if (!enabled || index < 0 || currentId == id)
        return;
    auto row = entries[index].toMap();
    const auto next = row.value("next").toLongLong();
    if (next <= 0 && !row.contains("trigger"))
        return;
    const auto previous = entries;
    row["paused"] = !row.value("paused").toBool();
    queuedAgents.remove(id);
    clearMatch(row);
    entries[index] = row;
    persist(&previous);
    arm();
}

void RoutineScheduler::remove(const QString &id) {
    const auto index = indexOf(id);
    if (!enabled || index < 0 || currentId == id)
        return;
    const auto previous = entries;
    queuedAgents.remove(id);
    entries.removeAt(index);
    persist(&previous);
    arm();
}

void RoutineScheduler::runNow(const QString &id) {
    const auto index = indexOf(id);
    if (enabled && !running() && index >= 0)
        start(index, false);
}

void RoutineScheduler::stop() {
    if (currentId.isEmpty())
        return;
    finish("stopped", tr("Routine stopped."));
    research.stop();
    synthesis.stop();
    arm();
}

void RoutineScheduler::setChatHistory(ChatHistory *history) {
    chatHistory = history;
}

void RoutineScheduler::setModelPrefs(ModelPrefs *prefs) {
    modelPrefs = prefs;
}

void RoutineScheduler::setProviderRegistry(AgentProviderRegistry *registry) {
    if (providerRegistry)
        disconnect(providerRegistry, &AgentProviderRegistry::changed, this, &RoutineScheduler::arm);
    providerRegistry = registry;
    if (providerRegistry)
        connect(providerRegistry, &AgentProviderRegistry::changed, this, &RoutineScheduler::arm);
    arm();
}

bool RoutineScheduler::persist(const QVariantList *previous) {
    settings.setValue("routines", entries);
    settings.sync();
    writingFailed = settings.status() != QSettings::NoError;
    if (writingFailed) {
        if (previous) {
            entries = *previous;
            settings.setValue("routines", entries);
        }
        statusMessage = tr("Could not save routine state.");
    }
    emit changed();
    return !writingFailed;
}

void RoutineScheduler::arm() {
    timer.stop();
    if (queuedAgents.removeIf([this](const QString &id) {
        const auto index = indexOf(id);
        return index < 0 || !canDispatch(entries[index].toMap());
    }))
        emit changed();
    if (!enabled || writingFailed || running() || (providerRegistry && providerRegistry->setupDeferred()))
        return;
    if (!queuedAgents.isEmpty()) {
        timer.start(0);
        return;
    }
    qint64 earliest = std::numeric_limits<qint64>::max();
    for (const auto &entry : entries) {
        const auto row = entry.toMap();
        const auto next = row.value("next").toLongLong();
        if (next > 0 && !row.value("paused").toBool())
            earliest = std::min(earliest, next);
    }
    if (earliest != std::numeric_limits<qint64>::max())
        timer.start(int(std::clamp<qint64>(earliest - QDateTime::currentMSecsSinceEpoch(), 0, std::numeric_limits<int>::max())));
}

void RoutineScheduler::runDue() {
    if (running() || writingFailed)
        return;
    while (!queuedAgents.isEmpty()) {
        const auto id = *queuedAgents.cbegin();
        queuedAgents.remove(id);
        const auto index = indexOf(id);
        if (index < 0)
            continue;
        const auto row = entries[index].toMap();
        if (row.contains("pendingId") && !row.value("paused").toBool() && canDispatch(row)) {
            start(index, true);
            return;
        }
        emit changed();
    }
    const auto now = QDateTime::currentMSecsSinceEpoch();
    qsizetype due = -1;
    qint64 earliest = std::numeric_limits<qint64>::max();
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const auto row = entries[i].toMap();
        const auto next = row.value("next").toLongLong();
        if (next > 0 && next <= now && next < earliest && !row.value("paused").toBool()) {
            earliest = next;
            due = i;
        }
    }
    if (due < 0) {
        arm();
        return;
    }
    start(due, true);
}

void RoutineScheduler::start(qsizetype index, bool scheduled) {
    timer.stop();
    if (providerRegistry && providerRegistry->setupDeferred())
        return;
    const auto previous = entries;
    auto row = entries[index].toMap();
    currentId = row.value("id").toString();
    const bool matched = row.contains("pendingId");
    const auto matchTime = row.value("matchedAt");
    if (matched) {
        queuedAgents.remove(currentId);
        clearMatch(row);
        if (scheduled)
            row["lastAuto"] = QDateTime::currentMSecsSinceEpoch();
    } else if (scheduled) {
        const qint64 interval = row.value("interval").toInt() * 60000LL;
        const auto first = row.value("next").toLongLong();
        const auto now = QDateTime::currentMSecsSinceEpoch();
        // Advance before contacting the provider so a crash cannot replay this occurrence.
        row["next"] = interval > 0 ? first + ((now - first) / interval + 1) * interval : 0;
    }
    const auto providerId = providerRegistry ? providerRegistry->activeProvider() : AgentProvider::defaultProviderId();
    auto modelOpts = modelPrefs ? modelPrefs->defaultsForProvider(providerId) : QVariantMap{};
    modelOpts.insert(QStringLiteral("provider"), providerId);
    auto run = modelOpts;
    run["runId"] = QUuid::createUuid().toString(QUuid::Id128);
    run["startedAt"] = QDateTime::currentMSecsSinceEpoch();
    run["scheduled"] = scheduled;
    if (matched) {
        run["trigger"] = row.value("trigger");
        run["matchedAt"] = matchTime;
    }
    row["run"] = run;
    row["state"] = "running";
    entries[index] = row;
    statusMessage = tr("Running %1…").arg(row.value("name").toString());
    if (!persist(&previous)) {
        currentId.clear();
        emit changed();
        return;
    }
    if (currentId.isEmpty())
        return;
    research.start(row.value("question").toString(), {}, row.value("instructions").toString(), {}, modelOpts);
}

void RoutineScheduler::finish(const QString &state, const QString &answer) {
    const auto index = indexOf(currentId);
    if (index < 0)
        return;
    auto row = entries[index].toMap();
    const auto routineId = currentId;
    currentId.clear();
    row["state"] = state;
    row["last"] = QDateTime::currentDateTimeUtc().toMSecsSinceEpoch();
    auto completed = row;
    completed.remove("run");
    entries[index] = completed;
    statusMessage = state == "finished" ? tr("Saved a routine report to the library.") : answer;
    QString routineChatId;
    if (state == "finished") {
        if (chatHistory && enabled) {
            routineChatId = chatHistory->appendExchange({}, row.value("question").toString(), answer);
            if (!routineChatId.isEmpty()) {
                chatHistory->rename(routineChatId, row.value("name").toString());
                chatHistory->markRoutine(routineChatId, routineId);
                chatHistory->setCompanion(routineChatId, row.value("companion").toString());
                chatHistory->setProvider(routineChatId, row.value("run").toMap().value("provider").toString());
                if (chatHistory->selected() != routineChatId)
                    chatHistory->setUnread(routineChatId, true);
            }
        }
        workspace.saveReport(row.value("name").toString(), answer, routineChatId);
    }
    workspace.recordRoutineRun(row, answer, routineChatId);
    persist();
    arm();
}

void RoutineScheduler::reset() {
    stop();
    timer.stop();
    queuedAgents.clear();
    entries.clear();
    currentId.clear();
    statusMessage.clear();
    writingFailed = false;
    if (enabled) {
        const QString path = settings.fileName();
        settings.clear();
        settings.sync();
        if (!path.isEmpty())
            QFile::remove(path);
    }
    emit changed();
}
