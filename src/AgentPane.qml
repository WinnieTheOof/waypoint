import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: pane
    required property var shell
    color: shell.surface
    border.color: shell.edge

    property string phase: "idle"
    property int generation: 0
    property int taskTab: -1
    property int pageRevision: -1
    property int loadChecks: 0
    property string goal: ""
    property string mode: "operate"
    property string status: ""
    property string workflowMode: ""
    property string suggestedUrl: ""
    property string suggestedFind: ""
    property string resultText: ""
    property var trace: []
    property var conversation: []
    property var nextAction: null
    property var snapshot: null
    readonly property bool running: phase !== "idle"
    readonly property int actionLimit: 12

    function loadWorkflow(entry) {
        if (running)
            return false
        prompt.text = entry.goal
        workflowMode = entry.mode
        status = qsTr("Review the workflow, then choose Run workflow.")
        prompt.forceActiveFocus()
        return true
    }

    function start(selectedMode) {
        const text = prompt.text.trim()
        if (!text || running || backend.busy || researchGroup.busy)
            return
        generation++
        workflowMode = ""
        mode = selectedMode
        goal = text
        taskTab = shell.activeTabId
        trace = []
        nextAction = null
        resultText = ""
        suggestedUrl = ""
        suggestedFind = ""
        pageRevision = -1
        snapshot = null
        if ((mode === "operate" || includePage.checked) && shell.page) {
            loadChecks = 0
            inspect()
        } else if (mode === "operate") {
            pageRevision = -1
            snapshot = { url: "", text: "", controls: [] }
            askModel(snapshot)
        } else {
            askModel(null)
        }
    }

    function cancel() {
        if (!running)
            return
        generation++
        settle.stop()
        responseDeadline.stop()
        nextAction = null
        phase = "idle"
        backend.stop()
        researchGroup.stop()
        status = qsTr("Task stopped.")
    }

    function stopWith(message) {
        settle.stop()
        responseDeadline.stop()
        nextAction = null
        phase = "idle"
        status = message
    }

    function inspect() {
        const page = shell.tabPage(taskTab)
        if (!page || !workspace.isWebUrl(page.url)) {
            stopWith(qsTr("The task’s browser tab is no longer available."))
            return
        }
        phase = "reading"
        status = qsTr("Inspecting the page…")
        if (page.loading) {
            if (++loadChecks <= 32) {
                settle.restart()
                return
            }
            stopWith(qsTr("The page is taking too long to load."))
            return
        }
        if (page.failure) {
            stopWith(page.failure)
            return
        }
        const ticket = generation
        const revision = page.revision
        responseDeadline.restart()
        page.runJavaScript(workspace.pageScript(), 1, function(data) {
            if (ticket !== generation || phase !== "reading")
                return
            responseDeadline.stop()
            if (shell.tabPage(taskTab) !== page || page.revision !== revision || !data?.id) {
                stopWith(qsTr("The page changed while the companion inspected it."))
                return
            }
            pageRevision = revision
            snapshot = data
            askModel(data)
        })
    }

    function askModel(data) {
        if (mode === "research") {
            phase = "research"
            snapshot = data
            status = qsTr("Researching primary and independent sources…")
            researchGroup.start(goal)
            return
        }
        phase = "thinking"
        status = qsTr("Waiting for Codex…")
        backend.askWithContext({
            question: goal,
            operate_tab: mode === "operate",
            browser_state: data && mode === "operate" ? {
                page: data.url, text: data.text, controls: data.controls,
                tabs: shell.tabMetadata(), steps: trace, remaining: actionLimit - trace.length
            } : "",
            page: data?.url || "",
            content: data && mode !== "operate" ? data.text : "",
            previous_turns: mode === "operate" ? "" : JSON.stringify(conversation.slice(-6)),
            user_instructions: workspace.instructions
        })
    }

    function propose(action) {
        let description = ""
        let address = ""
        const target = snapshot.controls.find(control => control.id === action.target && control.kind === action.kind)
        if (action.kind === "click" && target)
            description = target.link ? qsTr("Click “%1” at %2").arg(target.label).arg(target.link)
                : qsTr("Click “%1”").arg(target.label)
        else if (action.kind === "select" && target) {
            const option = target.options.find(option => option.value === action.value)
            if (option)
                description = qsTr("Choose “%1” in “%2”").arg(option.label).arg(target.label)
        } else if (action.kind === "type" && target && action.value.length <= 500)
            description = qsTr("Type “%1” into “%2”").arg(action.value).arg(target.label)
        else if (action.kind === "scroll" && ["up", "down"].includes(action.value))
            description = action.value === "down" ? qsTr("Scroll down") : qsTr("Scroll up")
        else if (action.kind === "navigate" && workspace.isWebUrl(action.value)) {
            address = action.value
            description = qsTr("Open %1 in a new tab").arg(address)
        } else if (action.kind === "switch_tab") {
            const tab = shell.tabMetadata().find(item => item.id === action.target)
            if (tab) {
                address = tab.page
                description = qsTr("Inspect tab “%1” at %2").arg(tab.title || tab.page).arg(tab.page)
            }
        }
        if (!description) {
            stopWith(qsTr("The companion proposed an action it could not verify."))
            return
        }
        nextAction = { action, description, address }
        phase = "approval"
        status = qsTr("Review the next step.")
    }

    function approve() {
        if (phase !== "approval" || !nextAction)
            return
        const step = nextAction
        nextAction = null
        phase = "acting"
        status = qsTr("Running the approved step…")
        const page = shell.tabPage(taskTab)
        if (shell.tabIndex(taskTab) < 0 || (pageRevision !== -1 && (!page || page.revision !== pageRevision))) {
            stopWith(qsTr("The page changed. Start again to review fresh controls."))
            return
        }
        const action = step.action
        if (action.kind === "navigate" || action.kind === "switch_tab") {
            if (action.kind === "switch_tab" &&
                !shell.tabMetadata().some(tab => tab.id === action.target && tab.page === step.address)) {
                stopWith(qsTr("The destination tab changed before approval."))
                return
            }
            const id = action.kind === "navigate" ? shell.openTab(step.address, true, null) : action.target
            if (id < 0 || !shell.chooseTab(id)) {
                stopWith(qsTr("The requested tab could not be opened."))
                return
            }
            taskTab = id
            stepFinished(step.description)
            return
        }

        if (!page) {
            stopWith(qsTr("Open a page before operating its controls."))
            return
        }
        shell.chooseTab(taskTab)
        const ticket = generation
        responseDeadline.restart()
        page.runJavaScript(workspace.pageScript(action, snapshot.id), 1, function(data) {
            if (ticket !== generation || phase !== "acting")
                return
            responseDeadline.stop()
            if (!data?.done) {
                stopWith(data?.error || qsTr("The page did not confirm the action."))
                return
            }
            stepFinished(step.description)
        })
    }

    function stepFinished(description) {
        trace = [...trace, description]
        loadChecks = 0
        settle.restart()
    }

    function complete(answer) {
        resultText = answer
        conversation = [...conversation, { role: "user", text: goal }, { role: "assistant", text: answer }].slice(-30)
        stopWith("")
    }

    Timer { id: settle; interval: 350; onTriggered: pane.inspect() }
    Timer {
        id: responseDeadline
        interval: 12000
        onTriggered: {
            pane.generation++
            pane.stopWith(qsTr("The page did not respond. Check the tab before retrying."))
        }
    }
    Connections {
        target: researchGroup
        function onChanged() {
            if (pane.phase === "research" && researchGroup.completedCount === 1)
                pane.status = qsTr("One research worker has returned. Waiting for the other…")
        }
        function onFailed(message) {
            if (pane.phase === "research")
                pane.stopWith(message)
        }
        function onReady(reports) {
            if (pane.phase !== "research")
                return
            pane.phase = "thinking"
            pane.status = qsTr("Comparing the research reports…")
            backend.askWithContext({
                question: ("Synthesize the supplied research reports for this task. "
                    + "Cite direct sources, distinguish uncertainty and note any failed searches.\n\n" + pane.goal),
                sources: JSON.stringify(reports),
                page: pane.snapshot?.url || "",
                content: pane.snapshot?.text || "",
                user_instructions: workspace.instructions
            })
        }
    }

    Connections {
        target: backend
        function onCompleted() {
            if (pane.phase !== "thinking")
                return
            if (!backend.succeeded) {
                pane.stopWith(backend.answer)
                return
            }
            if (pane.mode !== "operate" || backend.action.kind === "done") {
                if (pane.mode !== "operate") {
                    pane.suggestedUrl = String(backend.proposal)
                    pane.suggestedFind = pane.pageRevision >= 0 ? backend.findText : ""
                }
                pane.complete(backend.answer)
                return
            }
            if (pane.trace.length >= pane.actionLimit) {
                pane.complete(qsTr("The approved-step limit was reached. %1").arg(backend.answer))
                return
            }
            pane.resultText = backend.answer
            pane.propose(backend.action)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 9

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: qsTr("Companion")
                font.pixelSize: 24
                font.weight: Font.DemiBold
            }
            ToolButton {
                text: "⋯"
                Accessible.name: qsTr("Companion menu")
                onClicked: companionMenu.open()
                Menu {
                    id: companionMenu
                    MenuItem { text: qsTr("Instructions"); onTriggered: instructionsDialog.open() }
                    MenuItem {
                        text: qsTr("Export result to Downloads")
                        enabled: !pane.running && Boolean(pane.resultText)
                        onTriggered: {
                            const path = workspace.exportReport(pane.goal, pane.resultText)
                            pane.status = path ? qsTr("Exported to %1").arg(path) : qsTr("Could not export the report.")
                        }
                    }
                    MenuItem {
                        text: qsTr("Save workflow")
                        enabled: !pane.running && Boolean(prompt.text.trim()) && !shell.privateWindow
                        onTriggered: workflowDialog.open()
                    }
                }
            }
            ToolButton { text: "×"; Accessible.name: qsTr("Hide companion"); onClicked: shell.companionVisible = false }
        }

        Label {
            visible: pane.running
            Layout.fillWidth: true
            text: pane.goal
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.weight: Font.Medium
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            TextArea {
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                background: null
                text: (pane.trace.length ? pane.trace.map((s, i) => (i + 1) + ". " + s).join("\n") + "\n\n" : "")
                    + (pane.resultText || (pane.running ? "" : qsTr("Ask a question, research a topic, or give the companion a task on the current page.")))
            }
        }

        RowLayout {
            visible: !pane.running && Boolean(pane.resultText)
            Button { text: qsTr("Copy result"); onClicked: workspace.copy(pane.resultText) }
            Button {
                visible: !shell.privateWindow
                text: qsTr("Save report")
                onClicked: {
                    workspace.saveReport(pane.goal, pane.resultText)
                    pane.status = qsTr("Saved to Reports.")
                }
            }
        }

        RowLayout {
            visible: !pane.running && Boolean(pane.suggestedUrl || pane.suggestedFind)
            Button {
                visible: Boolean(pane.suggestedUrl)
                text: qsTr("Open suggested page")
                onClicked: {
                    if (shell.openTab(pane.suggestedUrl, true, null) >= 0)
                        pane.suggestedUrl = ""
                }
            }
            Button {
                visible: Boolean(pane.suggestedFind)
                text: qsTr("Find on page")
                onClicked: {
                    const page = shell.tabPage(pane.taskTab)
                    if (!page || page.revision !== pane.pageRevision) {
                        pane.status = qsTr("The page has changed. Ask again for the current page.")
                        return
                    }
                    shell.chooseTab(pane.taskTab)
                    page.findText(pane.suggestedFind)
                    pane.suggestedFind = ""
                }
            }
        }

        Label {
            visible: Boolean(pane.status)
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: pane.status
        }

        Label {
            visible: pane.phase === "approval"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: pane.nextAction?.description ?? ""
            font.weight: Font.DemiBold
        }

        RowLayout {
            visible: pane.running
            Button { visible: pane.phase === "approval"; text: qsTr("Approve step"); onClicked: pane.approve() }
            Button { text: qsTr("Stop task"); onClicked: pane.cancel() }
        }

        TextArea {
            id: prompt
            objectName: "prompt"
            Layout.fillWidth: true
            Layout.preferredHeight: 75
            visible: !pane.running
            placeholderText: qsTr("What should the companion do?")
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            onTextChanged: if (length > 4000) remove(4000, length)
        }

        CheckBox {
            id: includePage
            visible: !pane.running
            text: qsTr("Include current page in Ask and Research")
        }

        Button {
            visible: !pane.running && Boolean(pane.workflowMode)
            enabled: !backend.busy && !researchGroup.busy
            text: qsTr("Run workflow")
            onClicked: pane.start(pane.workflowMode)
        }

        RowLayout {
            visible: !pane.running
            Button {
                text: qsTr("Operate")
                enabled: !backend.busy && !researchGroup.busy && Boolean(prompt.text.trim())
                onClicked: pane.start("operate")
            }
            Button { text: qsTr("Ask"); enabled: !backend.busy && !researchGroup.busy && Boolean(prompt.text.trim()); onClicked: pane.start("ask") }
            Button { text: qsTr("Research"); enabled: !backend.busy && !researchGroup.busy && Boolean(prompt.text.trim()); onClicked: pane.start("research") }
        }
    }

    Dialog {
        id: workflowDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, shell.width - 30)
        modal: true
        title: qsTr("Save workflow")
        standardButtons: Dialog.Save | Dialog.Cancel
        onOpened: {
            workflowName.text = prompt.text.trim().split("\n")[0].slice(0, 100)
            workflowName.selectAll()
            workflowName.forceActiveFocus()
        }
        onAccepted: {
            workspace.saveWorkflow(workflowName.text || prompt.text, prompt.text,
                ["operate", "ask", "research"][workflowType.currentIndex])
            pane.status = qsTr("Saved to Workflows.")
        }
        ColumnLayout {
            width: parent.width
            TextField {
                id: workflowName
                Layout.fillWidth: true
                maximumLength: 160
                placeholderText: qsTr("Workflow name")
            }
            ComboBox {
                id: workflowType
                Layout.fillWidth: true
                model: [qsTr("Operate"), qsTr("Ask"), qsTr("Research")]
            }
        }
    }

    Dialog {
        id: instructionsDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, shell.width - 30)
        modal: true
        title: qsTr("Companion instructions")
        standardButtons: Dialog.Save | Dialog.Cancel
        onOpened: instructionsField.text = workspace.instructions
        onAccepted: workspace.instructions = instructionsField.text
        TextArea {
            id: instructionsField
            placeholderText: qsTr("How should the companion work with you?")
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
        }
    }
}
