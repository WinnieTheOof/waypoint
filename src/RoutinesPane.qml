import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: pane
    required property bool privateWindow
    required property var shell
    spacing: 10
    property var pendingRemoval: null
    property var editing: null
    readonly property var intervals: [0, 60, 1440, 10080]
    readonly property var frequencies: [qsTr("Once"), qsTr("Every hour"), qsTr("Every 24 hours"), qsTr("Every week")]

    function openHistory(id) {
        if (privateWindow || !id || !routineScheduler.routines.some(row => row.id === id))
            return
        history.routineId = id
        history.open()
        historyList.positionViewAtBeginning()
    }

    function runInfo(entry) {
        const parts = []
        if (entry.scheduled !== undefined)
            parts.push(entry.scheduled ? qsTr("Scheduled") : qsTr("Manual"))
        if (entry.provider)
            parts.push(typeof agentProviders === "undefined" ? entry.provider
                : agentProviders.providerDetails(entry.provider).name || entry.provider)
        if (entry.model)
            parts.push(entry.model)
        if (entry.companion)
            parts.push(entry.companion)
        return parts.join(" · ")
    }

    function openEditor(row) {
        if (privateWindow || row.state === "running")
            return
        editing = row
        nameField.text = row.name
        questionField.text = row.question
        interval.currentIndex = Math.max(0, intervals.indexOf(row.interval))
        keepTime.checked = true
        delayField.value = 5
        scheduleMessage.text = ""
        addRoutine.open()
    }

    function openDraft(question, name = "", minutes = 0) {
        if (privateWindow)
            return
        editing = null
        keepTime.checked = false
        delayField.value = 5
        interval.currentIndex = Math.max(0, intervals.indexOf(minutes))
        nameField.text = name || question.trim().split("\n")[0].slice(0, 100)
        questionField.text = question.trim()
        scheduleMessage.text = ""
        addRoutine.open()
    }

    function stateLabel(value) {
        switch (value) {
        case "running": return qsTr("Running")
        case "finished": return qsTr("Finished")
        case "failed": return qsTr("Failed")
        case "stopped": return qsTr("Stopped")
        case "interrupted": return qsTr("Interrupted")
        default: return qsTr("Scheduled")
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: qsTr("Research routines")
            wrapMode: Text.Wrap
            font.pixelSize: 19
            font.weight: Font.DemiBold
            Layout.fillWidth: true
        }
        Button {
            objectName: "newRoutine"
            visible: !pane.privateWindow
            text: qsTr("New routine")
            onClicked: pane.openDraft("")
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: Boolean(notice.text) || stopButton.visible
        Label {
            id: notice
            Layout.fillWidth: true
            text: pane.privateWindow ? qsTr("Routines are available in your regular browser profile.")
                : pane.shell.setupDeferred ? qsTr("Research routines wait until you set up an AI provider.")
                : routineScheduler.notice
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        Button {
            id: stopButton
            visible: !pane.privateWindow && routineScheduler.running
            text: qsTr("Stop routine")
            onClicked: routineScheduler.stop()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: !pane.privateWindow && routineScheduler.routines.length > 0
        TextField {
            id: search
            objectName: "routineSearch"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            placeholderText: qsTr("Search routines or companions")
            Accessible.name: placeholderText
            Keys.onEscapePressed: clear()
        }
        ComboBox {
            id: filter
            objectName: "routineFilter"
            implicitContentWidthPolicy: ComboBox.WidestText
            Accessible.name: qsTr("Routine status")
            model: [qsTr("All routines"), qsTr("Active"), qsTr("Paused"), qsTr("Past")]
        }
    }

    component Example: ItemDelegate {
        id: example
        required property int minutes
        required property string question
        readonly property string frequency: pane.frequencies[pane.intervals.indexOf(minutes)]
        readonly property color accent: pane.shell.profileAccent || palette.highlight
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        padding: 14
        Accessible.name: text + " · " + frequency
        Accessible.description: question
        background: Rectangle {
            radius: 12
            color: Qt.alpha(exampleTitle.color, example.down ? 0.14 : example.hovered ? 0.09 : 0.05)
            border.color: example.visualFocus ? example.accent : Qt.alpha(exampleTitle.color, 0.16)
        }
        contentItem: ColumnLayout {
            spacing: 5
            RowLayout {
                Layout.fillWidth: true
                Label {
                    id: exampleTitle
                    Layout.fillWidth: true
                    text: example.text
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                Label {
                    text: example.frequency
                    font.pixelSize: 12
                    opacity: 0.8
                }
                Label { text: "›"; font.pixelSize: 20; color: example.accent }
            }
            Label {
                Layout.fillWidth: true
                text: example.question
                opacity: 0.78
                wrapMode: Text.Wrap
            }
        }
        onClicked: pane.openDraft(question, text, minutes)
    }

    ScrollView {
        id: examples
        objectName: "routineExamples"
        visible: !pane.privateWindow && !routineScheduler.routines.length
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            width: examples.availableWidth
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: qsTr("Start with an example")
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Edit the question and timing before scheduling. Each run uses your AI provider.")
                wrapMode: Text.Wrap
            }
            Example {
                objectName: "browserUpdatesExample"
                text: qsTr("Browser updates")
                minutes: 10080
                question: qsTr("Summarize changes in Firefox and Chromium from the past week. Link to release notes and flag changes that affect Linux users.")
            }
            Example {
                objectName: "scienceBriefingExample"
                text: qsTr("Science briefing")
                minutes: 1440
                question: qsTr("Find three science stories from the past 24 hours. Explain each finding in one sentence and link to the original research.")
            }
            Example {
                objectName: "notesComparisonExample"
                text: qsTr("Compare note-taking apps")
                minutes: 0
                question: qsTr("Compare three open-source note-taking apps for Linux. Check offline editing, Markdown export and sync options against their documentation.")
            }
        }
    }

    ListView {
        id: list
        objectName: "routineResults"
        visible: !pane.privateWindow && routineScheduler.routines.length > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 7
        model: {
            const query = search.text.trim().toLocaleLowerCase()
            const status = filter.currentIndex
            return routineScheduler.routines.filter(row => {
                const active = row.state === "running" || (row.next > 0 && !row.paused)
                if ((status === 1 && !active) || (status === 2 && !row.paused)
                        || (status === 3 && (active || row.paused)))
                    return false
                return !query || row.name.toLocaleLowerCase().includes(query)
                    || row.question.toLocaleLowerCase().includes(query)
                    || (row.companion || "").toLocaleLowerCase().includes(query)
            })
        }
        delegate: Frame {
            id: row
            required property var modelData
            width: list.width
            ColumnLayout {
                anchors.fill: parent
                RowLayout {
                    Layout.fillWidth: true
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.name
                            textFormat: Text.PlainText
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: Boolean(text)
                            text: row.modelData.companion || ""
                            textFormat: Text.PlainText
                            opacity: 0.75
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }
                    ToolButton {
                        objectName: "routineHistory-" + row.modelData.id
                        text: qsTr("History")
                        Accessible.name: qsTr("Run history for %1").arg(row.modelData.name)
                        onClicked: pane.openHistory(row.modelData.id)
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: row.modelData.question
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: row.modelData.state === "running" ? qsTr("Running")
                        : row.modelData.paused ? qsTr("Paused") :
                        row.modelData.next > 0
                            ? qsTr("%1 · Next run %2").arg(pane.stateLabel(row.modelData.state))
                                .arg(new Date(row.modelData.next).toLocaleString(Qt.locale(), Locale.ShortFormat))
                            : pane.stateLabel(row.modelData.state)
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 4
                    ToolButton {
                        text: qsTr("Run now")
                        enabled: !routineScheduler.running
                        onClicked: if (pane.shell.requireProvider()) routineScheduler.runNow(row.modelData.id)
                    }
                    ToolButton {
                        text: row.modelData.paused ? qsTr("Resume") : qsTr("Pause")
                        enabled: row.modelData.next > 0 && row.modelData.state !== "running"
                        onClicked: routineScheduler.toggle(row.modelData.id)
                    }
                    ToolButton {
                        objectName: "editRoutine-" + row.modelData.id
                        text: qsTr("Edit")
                        enabled: row.modelData.state !== "running"
                        onClicked: pane.openEditor(row.modelData)
                    }
                    ToolButton {
                        text: qsTr("Remove")
                        enabled: row.modelData.state !== "running"
                        onClicked: {
                            pane.pendingRemoval = row.modelData
                            removeRoutine.open()
                        }
                    }
                }
            }
        }
        ColumnLayout {
            anchors.centerIn: parent
            visible: list.count === 0
            Label {
                text: qsTr("No matching routines.")
            }
            Button {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Clear filters")
                onClicked: {
                    search.clear()
                    filter.currentIndex = 0
                }
            }
        }
    }

    Dialog {
        id: history
        objectName: "routineHistoryDialog"
        property string routineId: ""
        readonly property var routine: routineId && !pane.privateWindow
            ? routineScheduler.routines.find(row => row.id === routineId) : null
        onRoutineChanged: {
            if (!routine && visible)
                Qt.callLater(() => { if (!history.routine) history.close() })
        }
        onClosed: routineId = ""
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? Math.min(540, parent.width - 30) : 540
        height: parent ? Math.min(600, parent.height - 30) : 540
        modal: true
        title: qsTr("Run history")
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: history.routine?.name || ""
                textFormat: Text.PlainText
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.75
                text: qsTr("Select a run to see its question and result. This list draws from your last 60 tasks.")
            }
            ListView {
                id: historyList
                objectName: "routineHistoryList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                ScrollBar.vertical: ScrollBar {}
                model: history.routine ? workspace.runs.filter(run => run.routineId === history.routineId) : []
                delegate: ItemDelegate {
                    id: runRow
                    required property var modelData
                    width: historyList.width
                    Accessible.name: [statusLabel.text, timeLabel.text, sourceLabel.text, preview.text].join(" ")
                    onClicked: {
                        const entry = modelData
                        history.close()
                        pane.shell.openDashboardLibrary("runs", entry)
                    }
                    contentItem: ColumnLayout {
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            Rectangle {
                                implicitWidth: 7
                                implicitHeight: 7
                                radius: 4
                                color: runRow.modelData.state === "finished" ? "#3eae85"
                                    : runRow.modelData.state === "failed" ? "#e16b58"
                                    : Qt.alpha(statusLabel.palette.text, 0.45)
                            }
                            Label {
                                id: statusLabel
                                Layout.fillWidth: true
                                text: pane.stateLabel(runRow.modelData.state)
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Label {
                                id: timeLabel
                                text: new Date(runRow.modelData.startedAt || runRow.modelData.date)
                                    .toLocaleString(Qt.locale(), Locale.ShortFormat)
                                font.pixelSize: 12
                                opacity: 0.8
                            }
                        }
                        Label {
                            id: sourceLabel
                            Layout.fillWidth: true
                            text: pane.runInfo(runRow.modelData)
                            textFormat: Text.PlainText
                            visible: Boolean(text)
                            font.pixelSize: 12
                            opacity: 0.8
                            wrapMode: Text.Wrap
                        }
                        Label {
                            id: preview
                            Layout.fillWidth: true
                            text: runRow.modelData.body
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.topMargin: 6
                            implicitHeight: 1
                            color: Qt.alpha(statusLabel.palette.text, 0.15)
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: historyList.count === 0
                    text: qsTr("No recent runs for this routine.")
                }
            }
        }
    }

    Dialog {
        id: removeRoutine
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? Math.min(380, parent.width - 30) : 380
        modal: true
        title: qsTr("Remove routine")
        standardButtons: Dialog.Yes | Dialog.No
        Label {
            width: parent.width
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: qsTr("Remove “%1” from the schedule?").arg(pane.pendingRemoval?.name || "")
        }
        onAccepted: {
            if (pane.pendingRemoval)
                routineScheduler.remove(pane.pendingRemoval.id)
            pane.pendingRemoval = null
        }
        onRejected: pane.pendingRemoval = null
    }

    Dialog {
        id: addRoutine
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? Math.min(480, parent.width - 30) : 480
        modal: true
        objectName: "routineEditor"
        title: pane.editing ? qsTr("Edit routine") : qsTr("Schedule research")
        footer: DialogButtonBox {
            Button {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                objectName: "saveRoutine"
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                highlighted: true
                text: pane.editing ? qsTr("Save changes") : pane.shell.setupDeferred ? qsTr("Set up AI") : qsTr("Schedule")
                enabled: !pane.privateWindow && Boolean(nameField.text.trim() && questionField.text.trim())
                onClicked: {
                    const minutes = pane.intervals[interval.currentIndex]
                    const row = pane.editing
                    if (!row && !pane.shell.requireProvider())
                        return
                    const saved = row
                        ? routineScheduler.edit(row.id, nameField.text, questionField.text, row.next,
                                                addRoutine.nextTime, minutes)
                        : routineScheduler.add(nameField.text, questionField.text, new Date(addRoutine.nextTime), minutes)
                    if (saved) {
                        search.clear()
                        filter.currentIndex = 0
                        addRoutine.close()
                    } else {
                        scheduleMessage.text = qsTr("Could not save this routine. Check its schedule and try again.")
                    }
                }
            }
        }
        height: parent ? Math.min(Math.max(0, parent.height - 24), form.implicitHeight + topPadding + bottomPadding
                                  + implicitHeaderHeight + implicitFooterHeight + 2 * spacing + 8) : 480
        property double now: Date.now()
        readonly property double nextTime: keepTime.checked && pane.editing
            ? pane.editing.next : now + delayField.value * 60000
        onAboutToShow: {
            now = Date.now()
            editorScroll.contentItem.contentY = 0
        }
        onOpened: {
            nameField.forceActiveFocus()
            nameField.selectAll()
        }

        Timer {
            running: addRoutine.opened
            interval: 1000
            repeat: true
            onTriggered: addRoutine.now = Date.now()
        }

        contentItem: ScrollView {
            id: editorScroll
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                id: form
                width: editorScroll.availableWidth
                Label {
                    Layout.fillWidth: true
                    visible: !pane.editing
                    text: qsTr("Waypoint runs public web research while the browser is open and saves the result in Reports.")
                    wrapMode: Text.Wrap
                }
                TextField {
                    id: nameField
                    objectName: "routineName"
                    Layout.topMargin: 8
                    Layout.fillWidth: true
                    placeholderText: qsTr("Routine name")
                    maximumLength: 120
                }
                TextArea {
                    id: questionField
                    objectName: "routineQuestion"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 90
                    placeholderText: qsTr("What should the companion research?")
                    wrapMode: TextEdit.Wrap
                    onTextChanged: if (length > 4000) remove(4000, length)
                }
                CheckBox {
                    id: keepTime
                    objectName: "keepRoutineTime"
                    visible: Boolean(pane.editing)
                    text: pane.editing?.next ? qsTr("Keep the scheduled time") : qsTr("Leave unscheduled")
                }
                RowLayout {
                    visible: !keepTime.checked
                    Label { text: qsTr("Starts in minutes") }
                    SpinBox { id: delayField; from: 1; to: 10080; value: 5; editable: true }
                }
                ComboBox {
                    id: interval
                    objectName: "routineInterval"
                    visible: addRoutine.nextTime > 0
                    Layout.fillWidth: true
                    model: pane.frequencies
                }
                Label {
                    objectName: "nextRoutineTime"
                    visible: addRoutine.nextTime > 0
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: (pane.editing?.paused ? qsTr("Paused · Scheduled for %1") : qsTr("Next run %1"))
                        .arg(new Date(addRoutine.nextTime).toLocaleString(Qt.locale(), Locale.ShortFormat))
                }
                Label { id: scheduleMessage; visible: Boolean(text); Layout.fillWidth: true; wrapMode: Text.Wrap }
            }
        }
    }
}
