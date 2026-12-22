import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

DashboardSection {
    id: card
    required property var agent
    property bool showEmpty: false
    heading: qsTr("Activity")
    kind: "activity"
    visible: !shell.privateWindow && (showEmpty || activity.length > 0 || workspace.runs.length > 0)
    canHideHistory: workspace.runs.length > 0
    rows: activity.concat(showHistory ? workspace.runs.slice(0, 3) : [])
    emptyText: qsTr("No active runs.")
    describe: entry => card.activityDetail(entry)
    onBrowse: {
        shell.activateBrowser()
        shell.openTaskHistory()
    }
    onSelected: entry => {
        shell.activateBrowser()
        if (entry.foreground) {
            shell.companionVisible = true
            shell.libraryVisible = false
        } else if (entry.activeRoutine) {
            shell.revealRoutine(entry.activeRoutine)
        } else {
            shell.openDashboardLibrary("runs", entry)
        }
    }

    readonly property var activity: {
        if (shell.privateWindow)
            return []
        const rows = agent.delegations.rows.slice()
        if (agent.running && agent.phase !== "delegated")
            rows.unshift({title: agent.goal, phase: agent.phase, foreground: true,
                         needsInput: agent.phase === "waiting_user"})
        for (const routine of routineScheduler.routines) {
            if (routine.state === "running" || routine.queued)
                rows.push({title: routine.name, queued: routine.queued, activeRoutine: routine.id})
        }
        return rows
    }

    function activityDetail(entry) {
        if (entry.needsInput)
            return qsTr("Needs input")
        if (entry.phase === "approval" || entry.phase === "revising")
            return qsTr("Needs review")
        if (entry.queued)
            return qsTr("Queued")
        if (entry.foreground || entry.activeRoutine || entry.runKey)
            return qsTr("Running")
        const state = {finished: qsTr("Finished"), blocked: qsTr("Blocked"), failed: qsTr("Failed"),
                       stopped: qsTr("Stopped"), interrupted: qsTr("Interrupted")}
        return [state[entry.state] || entry.state, entry.provider,
                entry.date ? new Date(entry.date).toLocaleString(Qt.locale(), Locale.ShortFormat) : ""]
            .filter(Boolean).join(" · ")
    }
}
