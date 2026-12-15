import QtQuick
import Waypoint.Native

Item {
    id: worker
    required property var shell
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
    property string expectedUrl: ""
    property string report: ""
    readonly property var page: tabId < 0 ? null : shell.tabPage(tabId)
    readonly property bool finished: phase === "done" || phase === "failed"
    signal checkpointReady(var checkpoint)
    onPageChanged: {
        if (phase === "waiting" && tabId >= 0 && !page)
            fail(qsTr("The worker tab was closed."))
    }

    function start(useSiteSignIns, checkpoint) {
        if (phase !== "idle")
            return
        if (checkpoint?.complete || checkpoint?.nextPage)
            observations = checkpoint.observations || []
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
        checkpointReady({ observations, complete, nextPage: address, interaction, userFeedback })
    }

    function waitForUser(request) {
        requestSerial++
        interaction = request
        status = qsTr("Waiting for your input.")
        phase = "waiting"
    }

    function respond(answer) {
        if (phase !== "waiting" || !interaction)
            return
        if (!page) {
            fail(qsTr("The worker tab was closed."))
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
        expectedUrl = String(page.url)
        saveCheckpoint(expectedUrl)
        phase = "loading"
        status = qsTr("Checking the worker tab again…")
        deadline.restart()
        navigationSettle.restart()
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
        const loading = phase === "loading"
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
        page.runJavaScript(workspace.researchScript(), 1, function(data) {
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
                browser_state: {
                    page: data.page,
                    text: data.text,
                    links: data.links.filter(link => !visitedUrls.includes(link.url)).map(link => ({
                        id: link.id, label: link.label, address: link.citation
                    })),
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
