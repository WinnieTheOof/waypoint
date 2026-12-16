import QtQuick

Item {
    id: manager
    required property var shell
    visible: false

    property int nextRunKey: 1
    property var active: []
    readonly property var rows: active.map(run => ({
        runKey: run.runKey,
        planId: run.planId,
        chatId: run.chatId,
        title: run.goal,
        goal: run.goal,
        phase: run.phase,
        needsInput: run.requests.length > 0,
        body: [run.status, ...statusLines(run), run.planText(true)].filter(Boolean).join("\n\n")
    }))
    readonly property var historyRows: shell.privateWindow ? workspace.runs : rows.concat(
        workspace.savedDelegations.filter(entry => !active.some(run => run.planId === entry.planId)), workspace.runs)
    signal settled(string chatId, string outcome, string message, var trace, bool saved, var table)

    function forChat(id) {
        return active.find(run => run.chatId === id) || null
    }

    function forKey(key) {
        return active.find(run => run.runKey === key) || null
    }

    function statusLines(run) {
        return run.progress.map(entry => entry.name + " · " + entry.status)
    }

    function createRun(chatId) {
        if (forChat(chatId))
            return null
        const run = runComponent.createObject(manager, { shell, chatId, runKey: nextRunKey++ })
        if (!run)
            return null
        active = [...active, run]
        run.checkpointChanged.connect(() => savePlan(run))
        run.completed.connect((answer, table) => finish(run, "finished", answer, table))
        run.failed.connect(message => finish(run, "blocked", message))
        return run
    }

    function release(run) {
        active = active.filter(entry => entry !== run)
        run.destroy()
    }

    function savePlan(run) {
        if (shell.privateWindow)
            return
        const id = workspace.saveDelegation(run.planId, {
            chatId: run.chatId, goal: run.goal, summary: run.summary, instructions: run.instructions,
            requestedMode: run.requestedMode,
            browserPermissions: run.browserPermissions,
            previousTurns: run.previousTurns, sources: run.attachedSources, body: run.planText(true),
            useMemory: run.useMemory, memoryOwner: run.memoryOwner,
            assignments: run.assignments.map((entry, index) => ({
                name: entry.name, objective: entry.objective, url: entry.url,
                checkpoint: run.checkpoints[index] || {}
            }))
        })
        if (id)
            run.planId = id
        run.planSaveError = id ? "" : qsTr("Could not save this plan for recovery.")
    }

    function pause(run) {
        if (!run || !active.includes(run))
            return
        run.cancel()
        const resumable = Boolean(run.planId)
        finish(run, resumable ? "paused" : "stopped",
            resumable ? qsTr("Workers paused. Review the saved plan to resume.") : qsTr("Task stopped."))
    }

    function pauseAll() {
        for (const run of active.slice())
            pause(run)
    }

    function finish(run, outcome, message, table = {}) {
        if (!active.includes(run))
            return
        const trace = statusLines(run)
        for (const entry of run.progress)
            for (const step of entry.controlSteps)
                trace.push(entry.name + " · " + step)
        let saved = false
        if (!shell.privateWindow) {
            if (outcome === "finished") {
                const draft = chatHistory.chat(run.chatId).draft || ""
                saved = Boolean(chatHistory.appendExchange(run.chatId, run.goal, message, draft, table))
                if (saved) {
                    if (run.memoryOwner)
                        chatHistory.setCompanion(run.chatId, run.memoryOwner)
                    if (chatHistory.selected !== run.chatId)
                        chatHistory.setUnread(run.chatId, true)
                }
                if (saved && run.allWorkersCompleted)
                    workspace.forgetDelegations(run.planId)
            }
            const details = trace.length ? trace.map((step, index) => (index + 1) + ". " + step).join("\n") + "\n\n" : ""
            workspace.recordRun(run.goal, "delegate", outcome, details + message + workspace.tableText(table), run.chatId)
        }
        settled(run.chatId, outcome, message, trace, saved, table)
        release(run)
    }

    Component {
        id: runComponent
        BrowseTeam {}
    }
}
