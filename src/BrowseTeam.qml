import QtQuick
import Waypoint.Native

Item {
    id: team
    required property var shell
    required property string chatId
    required property int runKey
    visible: false
    property string phase: "idle"
    property string requestedMode: "delegate"
    property var browserPermissions: workspace.defaultBrowserPermissions()
    property var modelOptions: ({})
    property string instructions: ""
    property string previousTurns: ""
    property bool useMemory: false
    property string memoryOwner: ""
    property string memoryContext: ""
    property var attachedSources: []
    property string goal: ""
    property string summary: ""
    property string status: ""
    property string planId: ""
    property string planSaveError: ""
    property bool useSiteSignIns: false
    property var assignments: []
    property var checkpoints: []
    property var progress: []
    readonly property bool busy: phase !== "idle" || coordinator.busy
    readonly property bool allWorkersCompleted: checkpoints.length >= 2 && checkpoints.every(entry => entry?.complete)
    readonly property var requests: progress.filter(entry => entry.request)
    signal completed(string answer, var table)
    signal failed(string message)
    signal checkpointChanged()

    function setContext(question, userInstructions, context, sources, includeMemory, memoryCompanion) {
        goal = question
        instructions = userInstructions
        previousTurns = context
        useMemory = Boolean(includeMemory) && !shell.privateWindow
        memoryOwner = memoryCompanion || ""
        memoryContext = useMemory ? workspace.memoryContext(memoryOwner) : ""
        attachedSources = sources
        useSiteSignIns = false
        summary = ""
        progress = []
        assignments = []
        checkpoints = []
    }

    function start(question, startingPage, userInstructions, context, sources, includeMemory, memoryCompanion) {
        if (busy)
            return
        setContext(question, userInstructions, context, sources, includeMemory, memoryCompanion)
        phase = "planning"
        status = qsTr("Planning the delegated work…")
        const hasExplicitUrl = /https?:\/\/\S+/i.test(goal)
        coordinator.askWithContext({
            question: goal,
            browser_role: "plan",
            research: !hasExplicitUrl,
            usage_chat: chatId,
            provider: modelOptions?.provider || "",
            model: modelOptions?.model || "",
            effort: modelOptions?.effort || "",
            user_instructions: instructions,
            user_memory: memoryContext,
            previous_turns: previousTurns,
            sources: attachedSources,
            page: startingPage || ""
        })
    }

    function restore(plan) {
        if (busy || (plan.assignments || []).length < 2)
            return false
        setContext(plan.goal, plan.instructions, plan.previousTurns, plan.sources || [], plan.useMemory, plan.memoryOwner)
        requestedMode = plan.requestedMode || "delegate"
        browserPermissions = plan.browserPermissions || workspace.defaultBrowserPermissions()
        summary = plan.summary
        checkpoints = plan.assignments.map(entry => entry.checkpoint)
        assignments = plan.assignments
        phase = "approval"
        status = qsTr("Review the saved plan before resuming the workers.")
        return true
    }

    function updateBrowserPermissions(permissions) {
        browserPermissions = permissions
        if (assignments.length >= 2)
            checkpointChanged()
    }

    function validAssignment(entry) {
        return typeof entry?.name === "string" && Boolean(entry.name.trim())
            && typeof entry.objective === "string" && Boolean(entry.objective.trim())
            && typeof entry.url === "string" && entry.url.length <= 2000 && workspace.isWebUrl(entry.url)
    }

    function presentPlan(overview, entries) {
        const proposed = Array.from(entries).filter(validAssignment).slice(0, 3)
        if (proposed.length < 2) {
            reject(overview)
            return
        }
        assignments = proposed.map(entry => ({ name: entry.name.trim().slice(0, 80),
            objective: entry.objective.trim().slice(0, 2400), url: entry.url }))
        checkpoints = assignments.map(() => null)
        summary = overview
        phase = "approval"
        status = qsTr("Review the starting pages before the workers begin.")
        checkpointChanged()
    }

    function replacePlan(overview, entries) {
        if ((phase !== "approval" && phase !== "revising") || entries.length < 2 || entries.length > 3
            || !entries.every(validAssignment))
            return false

        const revised = entries.map(entry => ({ name: entry.name.trim().slice(0, 80),
            objective: entry.objective.trim().slice(0, 2400), url: entry.url }))
        const previousCheckpoints = checkpoints
        const used = new Set()
        checkpoints = revised.map(entry => {
            const previous = assignments.findIndex((old, index) => !used.has(index)
                && old.objective === entry.objective && old.url === entry.url)
            if (previous < 0)
                return null
            used.add(previous)
            return previousCheckpoints[previous]
        })
        assignments = revised
        summary = overview.trim().slice(0, 8000)
        useSiteSignIns = false
        phase = "approval"
        status = qsTr("Review the updated assignments before starting the workers.")
        checkpointChanged()
        return true
    }

    function requestRevision(text) {
        const revision = text.trim()
        if (phase !== "approval" || !revision || coordinator.busy)
            return false
        phase = "revising"
        status = qsTr("Revising the delegated plan…")
        coordinator.askWithContext({
            question: revision,
            browser_role: "plan",
            usage_chat: chatId,
            provider: modelOptions?.provider || "",
            model: modelOptions?.model || "",
            effort: modelOptions?.effort || "",
            browser_state: { plan_revision: true, goal, overview: summary,
                assignments: assignments.map(entry => ({ name: entry.name, objective: entry.objective, url: entry.url })) },
            user_instructions: instructions,
            user_memory: memoryContext,
            previous_turns: previousTurns,
            sources: attachedSources
        })
        return true
    }

    function planText(markdown = false) {
        const sections = assignments.map((assignment, index) => {
            const checkpoint = checkpoints[index]
            const findings = (checkpoint?.observations || []).map(item => item.page + "\n" + item.findings)
            const steps = checkpoint?.controlSteps || []
            const state = checkpoint?.complete ? qsTr("Completed") : findings.length || steps.length
                ? qsTr("In progress") : qsTr("Pending")
            const heading = markdown ? "## " + assignment.name : assignment.name
            const pending = checkpoint?.interaction
            return [heading, state, assignment.url, assignment.objective,
                pending?.kind === "control" ? pending.label : pending?.message, ...steps, ...findings]
                .filter(Boolean).join("\n\n")
        })
        return [summary, ...sections].filter(Boolean).join("\n\n")
    }

    function saveCheckpoint(index, checkpoint) {
        if (phase !== "working")
            return
        checkpoints = checkpoints.map((entry, position) => position === index ? checkpoint : entry)
        checkpointChanged()
    }

    function acceptPlan() {
        if (phase !== "approval")
            return
        phase = "working"
        const signedIn = useSiteSignIns && !shell.privateWindow
        status = signedIn ? qsTr("Workers are using this profile’s site sign-ins.")
                          : qsTr("Workers are browsing in separate tabs.")
        for (let i = 0; i < workers.count; i++)
            (workers.itemAt(i) as BrowseWorker)?.start(signedIn, checkpoints[i])
        refreshProgress()
    }

    function cancel() {
        phase = "idle"
        coordinator.stop()
        for (let i = 0; i < workers.count; i++)
            (workers.itemAt(i) as BrowseWorker)?.stop()
    }

    function answerRequest(index, serial, answer) {
        const worker = workers.itemAt(index) as BrowseWorker
        if (phase === "working" && worker?.requestSerial === serial)
            worker.respond(answer)
    }

    function skipRequest(index, serial) {
        const worker = workers.itemAt(index) as BrowseWorker
        if (phase === "working" && worker?.requestSerial === serial)
            worker.skipRequest()
    }

    function declineControl(index, serial) {
        const worker = workers.itemAt(index) as BrowseWorker
        if (phase === "working" && worker?.requestSerial === serial)
            worker.respondToControl(false)
    }

    function reject(message) {
        phase = "idle"
        failed(message)
    }

    function refreshProgress() {
        if (phase !== "working")
            return
        const entries = []
        const findings = []
        for (let i = 0; i < workers.count; i++) {
            const worker = workers.itemAt(i) as BrowseWorker
            if (!worker)
                continue
            entries.push({
                name: assignments[i].name, status: worker.status, tabId: worker.tabId, index: i,
                serial: worker.requestSerial, request: worker.phase === "waiting" ? worker.interaction : null,
                controlSteps: worker.controlSteps
            })
            if (worker.phase === "done" || worker.phase === "failed") {
                findings.push({
                    name: assignments[i].name,
                    text: worker.report || worker.status,
                    completed: worker.phase === "done"
                })
            }
        }
        progress = entries
        status = requests.length ? qsTr("A worker is waiting for your input.")
            : useSiteSignIns && !shell.privateWindow ? qsTr("Workers are using this profile’s site sign-ins.")
            : qsTr("Workers are browsing in separate tabs.")
        if (!entries.length || findings.length !== assignments.length)
            return
        if (!findings.some(report => report.completed)) {
            reject(qsTr("The workers could not finish. Check their tabs and try again."))
            return
        }
        phase = "summarizing"
        status = qsTr("Comparing the workers’ findings…")
        const visitedPages = new Set()
        for (const checkpoint of checkpoints)
            for (const observation of checkpoint?.observations || [])
                visitedPages.add(observation.page)
        coordinator.askWithContext({
            question: "Compare the supplied browser worker findings for this goal and the reviewed plan. Cite pages that were "
                + "actually visited. Separate confirmed findings from unknowns and identify failed research.\n\n"
                + goal,
            usage_category: "delegated",
            usage_chat: chatId,
            provider: modelOptions?.provider || "",
            model: modelOptions?.model || "",
            effort: modelOptions?.effort || "",
            browser_state: { reviewed_plan: summary,
                assignments: assignments.map(entry => ({ name: entry.name, objective: entry.objective })),
                collected_items: typeof taskScratchpad !== "undefined" && taskScratchpad
                    ? taskScratchpad.contextPayload(chatId || "active") : [] },
            user_instructions: instructions,
            user_memory: memoryContext,
            previous_turns: previousTurns,
            result_table: true,
            table_source_urls: Array.from(visitedPages),
            sources: [...findings, ...attachedSources]
        })
    }

    CodexBackend {
        id: coordinator
        onTokenUsage: (category, ownerId, usage) => {
            if (!team.shell.privateWindow)
                workspace.recordTokenUsage(category, ownerId, usage)
        }
        onCompleted: {
            if (team.phase === "revising") {
                if (!coordinator.succeeded || !team.replacePlan(coordinator.answer, Array.from(coordinator.assignments))) {
                    team.phase = "approval"
                    team.status = qsTr("The companion could not revise this plan. %1").arg(coordinator.answer.slice(0, 600))
                }
                return
            }
            if (team.phase !== "planning" && team.phase !== "summarizing")
                return
            if (!coordinator.succeeded) {
                team.reject(coordinator.answer)
                return
            }
            if (team.phase === "summarizing") {
                team.phase = "idle"
                team.completed(coordinator.answer, coordinator.resultTable)
                return
            }
            team.presentPlan(coordinator.answer, coordinator.assignments)
        }
    }

    Repeater {
        id: workers
        model: team.assignments
        delegate: BrowseWorker {
            required property var modelData
            required property int index
            shell: team.shell
            chatId: team.chatId
            browserPermissions: team.browserPermissions
            modelOptions: team.modelOptions
            assignment: modelData
            onPhaseChanged: team.refreshProgress()
            onStatusChanged: team.refreshProgress()
            onTabIdChanged: team.refreshProgress()
            onInteractionChanged: team.refreshProgress()
            onCheckpointReady: function(checkpoint) { team.saveCheckpoint(index, checkpoint) }
        }
    }
}
