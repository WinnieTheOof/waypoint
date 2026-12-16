import QtQuick
import Waypoint.Native

Item {
    id: worker
    required property var shell
    required property string chatId
    required property var assignment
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
    readonly property int controlLimit: 6
    property string expectedUrl: ""
    property string report: ""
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
        phase = "loading"
        expectedUrl = checkpoint?.nextPage || assignment.url
        visitedUrls = observations.map(item => item.page)
        tabId = shell.openTab(expectedUrl, false, null, assignment.url, useSiteSignIns)
        if (tabId < 0) {
            fail(qsTr("Could not open a worker tab."))
            return
        }
        status = qsTr("Opening the starting page…")
        if (checkpoint?.interaction?.kind && checkpoint?.nextPage) {
            waitForUser(checkpoint.interaction)
            return
        }
        deadline.restart()
        navigationSettle.restart()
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

    function recheckPage() {
        expectedUrl = String(page.url)
        saveCheckpoint(expectedUrl)
        phase = "loading"
        status = qsTr("Checking the worker tab again…")
        deadline.restart()
        navigationSettle.restart()
    }

    function respondToControl(approved) {
        if (phase !== "waiting" || interaction?.kind !== "control" || !page)
            return
        const request = interaction
        interaction = null
        if (!approved) {
            recordControl(request, qsTr("Declined"))
            return
        }
        if (page.loading || page.revision !== snapshotRevision || !workspace.sameOrigin(assignment.url, page.url)) {
            recordControl(request, qsTr("Page changed before approval"))
            return
        }
        phase = "acting"
        status = qsTr("Running the approved page action…")
        const ticket = generation
        deadline.restart()
        page.runJavaScript(workspace.pageScript(request.action, snapshot.actionSnapshot), 1, function(data) {
            if (ticket !== generation || phase !== "acting")
                return
            deadline.stop()
            recordControl(request, data?.done ? qsTr("Approved and applied") : qsTr("The page did not confirm the action"))
        })
    }

    function recordControl(request, outcome) {
        controlSteps = [...controlSteps, request.label + " · " + outcome]
        recheckPage()
    }

    function proposeControl(action) {
        const description = workspace.pageControlDescription(action, snapshot.controls)
        if (!description || controlSteps.length >= controlLimit) {
            fail(qsTr("This worker could not verify another page action."))
            return
        }
        const control = snapshot.controls.find(item => item.kind === action.kind && item.id === action.target)
        const label = action.kind === "type" ? qsTr("Enter text in “%1”").arg(control.label) : description
        waitForUser({ kind: "control", message: description, label, page: snapshot.page, action })
        saveCheckpoint(String(page.url))
    }

    function skipRequest() {
        if (phase === "waiting")
            fail(qsTr("Skipped by the user."))
    }

    function fail(message) {
        generation++
        deadline.stop()
        navigationSettle.stop()
        model.stop()
        status = message
        phase = "failed"
    }

    function stop() {
        if (finished || phase === "idle")
            return
        const loading = phase === "loading" || phase === "acting"
        fail(qsTr("Worker stopped."))
        if (loading)
            page?.stop()
    }

    function readPage() {
        if (phase !== "loading" || !page)
            return
        if (page.loading)
            return
        if (page.failure) {
            fail(page.failure)
            return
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
            snapshot = data
            snapshotRevision = revision
            visitedUrls = [...visitedUrls, expectedUrl, String(page.url)]
            phase = "thinking"
            status = qsTr("Reviewing %1").arg(data.title || data.page)
            model.askWithContext({
                question: assignment.objective,
                browser_role: "worker",
                usage_chat: chatId,
                browser_state: {
                    page: data.page,
                    text: data.text,
                    links: data.links.filter(link => !visitedUrls.includes(link.url)).map(link => ({
                        id: link.id, label: link.label, address: link.citation
                    })),
                    controls: data.controls,
                    control_steps: controlSteps,
                    control_steps_remaining: controlLimit - controlSteps.length,
                    observations: observations,
                    user_feedback: userFeedback,
                    pages_remaining: 3 - observations.length
                }
            })
        })
    }

    function complete(restored = false) {
        report = observations.map(item => item.page + "\n" + item.findings).join("\n\n")
        status = qsTr("Finished · %n page(s)", "", observations.length)
        if (!restored)
            saveCheckpoint("", true)
        phase = "done"
    }

    CodexBackend {
        id: model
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
                worker.phase = "loading"
                worker.expectedUrl = String(worker.page.url)
                deadline.restart()
                navigationSettle.restart()
                return
            }
            const action = model.action.kind
            if (["click", "type", "select", "scroll"].includes(action)) {
                worker.proposeControl(model.action)
                return
            }
            if (action === "ask_user" || action === "manual_step") {
                worker.waitForUser({ kind: action, message: model.answer.slice(0, 500), page: worker.snapshot.page })
                const current = String(worker.page.url)
                worker.saveCheckpoint(current === worker.snapshot.page ? current : "")
                return
            }
            worker.observations = [...worker.observations, {
                page: worker.snapshot.page,
                findings: model.answer.slice(0, 1300)
            }]
            if (model.action.kind !== "navigate" || worker.observations.length >= 3) {
                worker.complete()
                return
            }
            const link = worker.snapshot.links.find(entry => entry.id === model.action.target)
            if (!link || worker.visitedUrls.includes(link.url) || !workspace.sameOrigin(worker.assignment.url, link.url)) {
                worker.complete()
                return
            }
            worker.saveCheckpoint(link.url === link.citation ? link.url : "")
            worker.phase = "loading"
            worker.expectedUrl = link.url
            worker.status = qsTr("Following “%1”").arg(link.label)
            worker.page.url = link.url
            deadline.restart()
            navigationSettle.restart()
        }
    }

    Connections {
        target: worker.page
        function onVisited() { navigationSettle.restart() }
        function onFailureChanged() {
            if (worker.phase === "loading" && worker.page?.failure)
                worker.fail(worker.page.failure)
        }
    }
    Timer { id: navigationSettle; interval: 180; onTriggered: worker.readPage() }
    Timer { id: deadline; interval: 18000; onTriggered: worker.fail(qsTr("The worker’s page did not respond.")) }
}
