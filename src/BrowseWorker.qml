import QtQuick
import Waypoint.Native

Item {
    id: worker
    required property var shell
    required property string chatId
    required property var browserPermissions
    required property var assignment
    property var modelOptions: ({})
    visible: false

    property string status: ""
    property string phase: "idle"
    property int tabId: -1
    property int generation: 0
    property var observations: []
    property var visitedUrls: []
    property var snapshot: null
    property int snapshotRevision: -1
    property var interaction: null
    property int requestSerial: 0
    property var userFeedback: []
    property var controlSteps: []
    readonly property int controlLimit: 12
    property string expectedUrl: ""
    property string report: ""
    property int loadChecks: 0
    property bool retriedRootOrigin: false
    readonly property var page: tabId < 0 ? null : shell.tabPage(tabId)
    readonly property bool finished: phase === "done" || phase === "failed"
    signal checkpointReady(var checkpoint)
    onPageChanged: {
        if ((phase === "waiting" || phase === "acting") && tabId >= 0 && !page)
            fail(qsTr("The worker tab was closed."))
    }

    function start(useSiteSignIns, checkpoint) {
        if (phase !== "idle")
            return
        if (checkpoint?.complete || checkpoint?.nextPage)
            observations = checkpoint.observations || []
        controlSteps = checkpoint?.controlSteps || []
        if (checkpoint?.complete && observations.length) {
            complete(true)
            return
        }
        userFeedback = checkpoint?.userFeedback || []
        loadChecks = 0
        retriedRootOrigin = false
        phase = "loading"
        expectedUrl = checkpoint?.nextPage || assignment.url
        visitedUrls = observations.map(item => item.page)
        tabId = shell.openTab(expectedUrl, false, null, assignment.url, useSiteSignIns)
        if (tabId < 0) {
            fail(qsTr("Could not open a worker tab."))
            return
        }
        if (!shell.privateWindow)
            model.prewarmOperateSession(sessionOptions())
        status = qsTr("Opening the starting page…")
        if (checkpoint?.interaction?.kind && checkpoint?.nextPage) {
            waitForUser(checkpoint.interaction)
            return
        }
        deadline.restart()
        navigationSettle.schedule()
    }

    function saveCheckpoint(address, complete = false) {
        checkpointReady({ observations, complete, nextPage: address, interaction, userFeedback, controlSteps })
    }

    function waitForUser(request) {
        requestSerial++
        interaction = request
        status = request.kind === "control" ? qsTr("Waiting for page action approval.") : qsTr("Waiting for your input.")
        phase = "waiting"
    }

    function respond(answer) {
        if (phase !== "waiting" || !interaction)
            return
        if (!page) {
            fail(qsTr("The worker tab was closed."))
            return
        }
        if (interaction.kind === "control") {
            respondToControl(true)
            return
        }
        const reply = answer.trim().slice(0, 800)
        const manual = interaction.kind === "manual_step"
        if (!manual && !reply)
            return
        userFeedback = [...userFeedback.slice(-3), {
            request: interaction.message, reply: manual ? "" : reply, continued: manual
        }]
        interaction = null
        recheckPage()
    }

    function recheckPage(fast = false) {
        expectedUrl = String(page.url)
        saveCheckpoint(expectedUrl)
        loadChecks = 0
        phase = "loading"
        status = qsTr("Checking the worker tab again…")
        deadline.restart()
        navigationSettle.schedule(fast)
    }

    function respondToControl(approved) {
        if (phase !== "waiting" || interaction?.kind !== "control" || !page)
            return
        const request = interaction
        interaction = null
        const blocked = workspace.browserActionDecision(browserPermissions, request.action, snapshot?.controls || []) === "block"
        if (!approved || blocked) {
            const outcome = blocked ? qsTr("Blocked by browser permissions") : qsTr("Declined")
            if (request.link) {
                controlSteps = [...controlSteps, request.label + " · " + outcome]
                observations = [...observations, request.observation]
                complete()
            } else {
                recordControl(request, outcome)
            }
            return
        }
        applyControl(request, false)
    }

    function applyControl(request, automatic, remaining = []) {
        if (!snapshot
                || (page.loading && Number(page.loadProgress || 0) < 80)
                || page.revision !== snapshotRevision
                || !workspace.sameOrigin(assignment.url, page.url)) {
            if (request.link) {
                recheckPage()
            } else {
                recordControl(request, qsTr("The page changed before the action"))
            }
            return
        }
        if (request.link) {
            controlSteps = [...controlSteps, request.label + " · " + qsTr("Approved and applied")]
            observations = [...observations, request.observation]
            followLink(request.link)
            return
        }
        if (request.action.kind === "go_back") {
            const applied = automatic ? qsTr("Applied automatically") : qsTr("Approved and applied")
            page.goBack()
            recordControl(request, applied)
            return
        }
        phase = "acting"
        status = automatic ? qsTr("Running an automatic step…") : qsTr("Running the approved page action…")
        const ticket = generation
        deadline.restart()
        const action = Object.assign({}, request.action, { automatic })
        page.runJavaScript(workspace.pageScript(action, snapshot.actionSnapshot), 1, function(data) {
            if (ticket !== generation || phase !== "acting")
                return
            deadline.stop()
            if (automatic && data?.reviewRequired) {
                waitForUser(request)
                saveCheckpoint(String(page.url))
                return
            }
            const applied = automatic ? qsTr("Applied automatically") : qsTr("Approved and applied")
            const stable = data?.done && page && !page.loading && page.revision === snapshotRevision
                && workspace.sameOrigin(assignment.url, page.url)
            const outcome = data?.done ? applied : qsTr("The page did not confirm the action")
            controlSteps = [...controlSteps, request.label + " · " + outcome]
            if (automatic && stable && remaining.length && controlSteps.length < controlLimit) {
                proposeControl(remaining[0], remaining.slice(1))
                return
            }
            if (page)
                recheckPage(Boolean(stable))
        })
    }

    function recordControl(request, outcome) {
        controlSteps = [...controlSteps, request.label + " · " + outcome]
        recheckPage()
    }

    function proposeControl(action, remaining = []) {
        const description = workspace.pageControlDescription(action, snapshot.controls)
        if (!description || controlSteps.length >= controlLimit) {
            fail(qsTr("This worker could not verify another page action."))
            return
        }
        const control = snapshot.controls.find(item => item.kind === action.kind && item.id === action.target)
        const label = action.kind === "type" ? qsTr("Enter text in “%1”").arg(control.label) : description
        const request = { kind: "control", message: description, label, page: snapshot.page, action }
        const decision = workspace.browserActionDecision(browserPermissions, action, snapshot.controls)
        if (decision === "allow")
            applyControl(request, true, remaining)
        else if (decision === "block")
            recordControl(request, qsTr("Blocked by browser permissions"))
        else {
            waitForUser(request)
            saveCheckpoint(String(page.url))
        }
    }

    function requestLink(link, observation) {
        const action = { kind: "worker_link" }
        const decision = workspace.browserActionDecision(browserPermissions, action, [])
        if (decision === "allow") {
            observations = [...observations, observation]
            followLink(link)
            return
        }
        const label = qsTr("Follow “%1”").arg(link.label)
        if (decision === "block") {
            controlSteps = [...controlSteps, label + " · " + qsTr("Blocked by browser permissions")]
            observations = [...observations, observation]
            complete()
            return
        }
        waitForUser({ kind: "control", message: label, label, page: link.citation, action, link, observation })
        saveCheckpoint(String(page.url))
    }

    function followLink(link) {
        saveCheckpoint(link.url === link.citation ? link.url : "")
        loadChecks = 0
        phase = "loading"
        expectedUrl = link.url
        status = qsTr("Following “%1”").arg(link.label)
        page.url = link.url
        deadline.restart()
        navigationSettle.schedule()
    }

    function skipRequest() {
        if (phase === "waiting")
            fail(qsTr("Skipped by the user."))
    }

    function fail(message) {
        generation++
        deadline.stop()
        navigationSettle.stop()
        status = message
        phase = "failed"
        model.stop()
    }

    function stop() {
        if (finished || phase === "idle")
            return
        const loading = phase === "loading" || phase === "acting"
        fail(qsTr("Worker stopped."))
        if (loading)
            page?.stop()
    }

    function sanitizePageError(message) {
        let text = String(message || "")
            .replace(/<[^>]+>/g, "")
            .replace(/\$\d+/g, "")
            .replace(/\s+/g, " ")
            .trim()
        text = text.replace(/:\s*$/, "").trim()
        return text || qsTr("The page could not be loaded.")
    }

    function rootOriginUrl(address) {
        const match = String(address || "").trim().match(/^(https?:\/\/[^\/?#]+)(\/[^?#]*)?/i)
        if (!match)
            return ""
        const path = match[2] || "/"
        return (path && path !== "/") ? (match[1] + "/") : ""
    }

    function isNotFoundError(message) {
        const lower = String(message || "").toLowerCase()
        return lower.includes("no webpage was found")
            || lower.includes("404")
            || lower.includes("not found")
    }

    function tryRootOriginFallback(reason) {
        if (retriedRootOrigin || observations.length > 0 || !page || !isNotFoundError(reason))
            return false
        const fallback = rootOriginUrl(expectedUrl || assignment.url)
        if (!fallback || fallback === expectedUrl)
            return false
        retriedRootOrigin = true
        loadChecks = 0
        phase = "loading"
        expectedUrl = fallback
        status = qsTr("Starting page not found — opening site home…")
        page.url = fallback
        deadline.restart()
        navigationSettle.schedule()
        return true
    }

    function readPage() {
        if (phase !== "loading" || !page)
            return
        if (page.failure) {
            if (tryRootOriginFallback(page.failure))
                return
            fail(sanitizePageError(page.failure))
            return
        }
        if (page.loading) {
            const progress = Number(page.loadProgress || 0)
            if (!(loadChecks >= 10 && progress >= 80)) {
                loadChecks++
                navigationSettle.schedule()
                return
            }
        }
        if (!workspace.sameOrigin(assignment.url, page.url)) {
            fail(qsTr("The page left the worker’s approved site."))
            return
        }
        const ticket = generation
        const revision = page.revision
        phase = "reading"
        status = qsTr("Reading the page…")
        deadline.restart()
        page.runJavaScript(workspace.workerScript(), 1, function(data) {
            if (ticket !== generation || phase !== "reading")
                return
            deadline.stop()
            if (!page || page.revision !== revision || !data?.page) {
                fail(qsTr("The page changed while the worker was reading it."))
                return
            }
            const titleLower = String(data.title || "").toLowerCase()
            if ((titleLower.includes("404") || titleLower.includes("page not found") || titleLower.includes("not found"))
                    && tryRootOriginFallback(data.title))
                return
            snapshot = data
            snapshotRevision = revision
            visitedUrls = [...visitedUrls, expectedUrl, String(page.url)]
            askSnapshot()
        })
    }

    function sessionOptions() {
        return {
            question: assignment.objective,
            browser_role: "worker",
            operate_session: worker.shell.privateWindow ? "" : "worker",
            usage_chat: chatId,
            provider: modelOptions?.provider || "",
            model: modelOptions?.model || "",
            effort: modelOptions?.effort || "",
        }
    }

    function askSnapshot() {
        const data = snapshot
        phase = "thinking"
        status = qsTr("Reviewing %1").arg(data.title || data.page)
        model.askWithContext(Object.assign(sessionOptions(), {
            browser_state: {
                page: data.page,
                text: data.text,
                links: data.links.filter(link => !visitedUrls.includes(link.url)).map(link => ({
                    id: link.id, label: link.label, address: link.citation
                })),
                controls: data.controls,
                permissions: browserPermissions,
                control_steps: controlSteps,
                control_steps_remaining: controlLimit - controlSteps.length,
                observations: observations,
                collected_items: typeof taskScratchpad !== "undefined" && taskScratchpad
                    ? taskScratchpad.contextPayload(chatId || "active") : [],
                user_feedback: userFeedback,
                pages_remaining: 3 - observations.length
            }
        }))
    }

    function complete(restored = false) {
        model.endOperateSession()
        report = observations.map(item => item.page + "\n" + item.findings).join("\n\n")
        status = qsTr("Finished · %n page(s)", "", observations.length)
        if (!restored)
            saveCheckpoint("", true)
        phase = "done"
    }

    CodexBackend {
        id: model
        allowCodexSessionConfig: !worker.shell.privateWindow && typeof agentProviders !== "undefined"
            && Boolean(agentProviders?.allowCodexSessionConfig)
        onTokenUsage: (category, ownerId, usage) => {
            if (!worker.shell.privateWindow)
                workspace.recordTokenUsage(category, ownerId, usage)
        }
        onCompleted: {
            if (worker.phase !== "thinking")
                return
            if (!model.succeeded) {
                worker.fail(model.answer)
                return
            }
            if (!worker.page) {
                worker.fail(qsTr("The worker tab was closed."))
                return
            }
            if (worker.page.revision !== worker.snapshotRevision) {
                worker.loadChecks = 0
                worker.phase = "loading"
                worker.expectedUrl = String(worker.page.url)
                deadline.restart()
                navigationSettle.schedule()
                return
            }
            const action = model.action.kind
            if (action === "save_item") {
                if (worker.controlSteps.length >= worker.controlLimit) {
                    worker.fail(qsTr("This worker could not verify another page action."))
                    return
                }
                if (typeof taskScratchpad !== "undefined" && taskScratchpad) {
                    const saved = taskScratchpad.addItemFromJson(worker.chatId || "active", model.action.value || "")
                    if (saved.ok) {
                        worker.controlSteps = [...worker.controlSteps, qsTr("Saved “%1”").arg(saved.title)]
                        if (worker.page.loading || !workspace.sameOrigin(worker.assignment.url, worker.page.url)
                                || worker.page.revision !== worker.snapshotRevision)
                            worker.recheckPage()
                        else {
                            worker.saveCheckpoint(String(worker.page.url))
                            worker.askSnapshot()
                        }
                        return
                    }
                }
                worker.recordControl({ label: qsTr("Save item") }, qsTr("Could not parse item"))
                return
            }
            if (["click", "type", "select", "scroll", "press_key", "go_back"].includes(action)) {
                worker.proposeControl(model.action, model.batchedActions)
                return
            }
            if (action === "ask_user" || action === "manual_step") {
                worker.waitForUser({ kind: action, message: model.answer.slice(0, 500), page: worker.snapshot.page })
                const current = String(worker.page.url)
                worker.saveCheckpoint(current === worker.snapshot.page ? current : "")
                return
            }
            const observation = {
                page: worker.snapshot.page,
                findings: model.answer.slice(0, 1300)
            }
            if (model.action.kind !== "navigate" || worker.observations.length >= 2) {
                worker.observations = [...worker.observations, observation]
                worker.complete()
                return
            }
            const link = worker.snapshot.links.find(entry => entry.id === model.action.target)
            if (!link || worker.visitedUrls.includes(link.url) || !workspace.sameOrigin(worker.assignment.url, link.url)) {
                worker.observations = [...worker.observations, observation]
                worker.complete()
                return
            }
            worker.requestLink(link, observation)
        }
    }

    Connections {
        target: worker.page
        function onVisited() { navigationSettle.schedule() }
        function onFailureChanged() {
            if (worker.phase === "loading" && worker.page?.failure) {
                if (worker.tryRootOriginFallback(worker.page.failure))
                    return
                worker.fail(worker.sanitizePageError(worker.page.failure))
            }
        }
    }
    Timer {
        id: navigationSettle
        function schedule(fast = false) {
            interval = fast ? 60 : 350
            restart()
        }
        onTriggered: worker.readPage()
    }
    Timer { id: deadline; interval: 30000; onTriggered: worker.fail(qsTr("The worker’s page did not respond.")) }
}
