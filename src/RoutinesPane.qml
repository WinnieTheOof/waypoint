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
    readonly property var triggers: ["meeting", "task", "followUp", "calendar"]
    readonly property var triggerNames: [qsTr("After a meeting is transcribed"), qsTr("When I add a task"),
                                         qsTr("When a meeting suggests a task"), qsTr("15 minutes before a calendar event")]
    readonly property string provider: typeof agentProviders !== "undefined" && agentProviders.configured
        ? agentProviders.activeProvider : ""
    readonly property color surface: typeof theme !== "undefined" ? theme.background : addRoutine.palette.window
    readonly property color foreground: typeof theme !== "undefined" ? theme.foreground : addRoutine.palette.windowText

    // Keep popups opaque on software-rendered desktops without Material shadows.
    component DialogSurface: Rectangle {
        color: pane.surface
        radius: 24
        border.color: Qt.alpha(pane.foreground, 0.18)
    }

    function showList(agentsOnly, id = "") {
        const target = id && routineScheduler.routines.find(row => row.id === id)
        search.text = target?.name || ""
        filter.currentIndex = agentsOnly ? 5 : 0
        const index = target ? list.model.findIndex(row => row.id === id) : -1
        list.currentIndex = Math.max(0, index)
        list.positionViewAtIndex(list.currentIndex, ListView.Beginning)
        if (target)
            list.forceActiveFocus()
    }

    function showPending() {
        search.clear()
        filter.currentIndex = 4
        list.positionViewAtBeginning()
    }

    function matchLabel(row) {
        const meeting = row.trigger === "meeting"
        const items = row.trigger === "calendar" ? meetingCalendar.events : meeting ? meetings.entries : meetings.tasks
        const source = items.find(item => item.id === row.pendingId)
        const date = new Date(row.matchedAt).toLocaleString(Qt.locale(), Locale.ShortFormat)
        return qsTr("Matched %1 · %2").arg(date).arg(source?.title || source?.text || "")
    }

    function agentLabel(row) {
        const event = triggerNames[triggers.indexOf(row.trigger)]
        const mode = row.autoProvider
            ? qsTr("Automatic with %1").arg(agentProviders.providerDetails(row.autoProvider).name || row.autoProvider)
            : qsTr("Ask first")
        return [event, row.keyword ? qsTr("Contains “%1”").arg(row.keyword) : "", mode].filter(Boolean).join(" · ")
    }

    function openHistory(id) {
        if (privateWindow || !id || !routineScheduler.routines.some(row => row.id === id))
            return
        history.routineId = id
        history.open()
        historyList.positionViewAtBeginning()
    }

    function runInfo(entry) {
        const parts = []
        if (entry.trigger)
            parts.push(entry.scheduled ? qsTr("Automatic") : qsTr("Approved"),
                       entry.trigger === "calendar" ? qsTr("Calendar")
                       : entry.trigger === "meeting" ? qsTr("Meeting")
                       : entry.trigger === "followUp" ? qsTr("Meeting follow-up") : qsTr("Task"))
        else if (entry.scheduled !== undefined)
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
        addRoutine.isAgent = Boolean(row.trigger)
        triggerPicker.currentIndex = Math.max(0, triggers.indexOf(row.trigger))
        keywordField.text = row.keyword || ""
        automatic.checked = Boolean(provider) && provider === row.autoProvider
        nameField.text = row.name
        questionField.text = row.question
        interval.currentIndex = Math.max(0, intervals.indexOf(row.interval))
        keepTime.checked = true
        delayField.value = 5
        scheduleMessage.text = ""
        addRoutine.open()
    }

    function openDraft(question, name = "", minutes = 0, trigger = "", keyword = "") {
        if (privateWindow)
            return
        editing = null
        addRoutine.isAgent = Boolean(trigger)
        triggerPicker.currentIndex = Math.max(0, triggers.indexOf(trigger))
        keywordField.text = keyword
        automatic.checked = false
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

    Label {
        text: qsTr("Research routines")
        wrapMode: Text.Wrap
        font.pixelSize: 19
        font.weight: Font.DemiBold
        Layout.fillWidth: true
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !pane.privateWindow
        Button {
            objectName: "newAgent"
            text: qsTr("New agent")
            background: Rectangle {
                radius: height / 2
                color: Qt.alpha(pane.foreground, parent.down ? 0.18 : parent.hovered ? 0.13 : 0.08)
                border.color: parent.visualFocus ? pane.foreground : Qt.alpha(pane.foreground, 0.22)
            }
            onClicked: pane.openDraft("", "", 0, "meeting")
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
            model: [qsTr("All routines"), qsTr("Active"), qsTr("Paused"), qsTr("Past"), qsTr("Needs review"),
                    qsTr("Agents"), qsTr("Calendar")]
        }
    }

    RoutineWeek {
        id: week
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: !pane.privateWindow && filter.currentIndex === 6 && routineScheduler.routines.length > 0
        routines: visible ? routineScheduler.routines : []
        onSelectedDayChanged: list.positionViewAtBeginning()
    }

    component Example: ItemDelegate {
        id: example
        required property int minutes
        required property string question
        property string trigger: ""
        property string keyword: ""
        readonly property string frequency: trigger ? qsTr("Agent") : pane.frequencies[pane.intervals.indexOf(minutes)]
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
        onClicked: pane.openDraft(question, text, minutes, trigger, keyword)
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
                objectName: "meetingAgentExample"
                text: qsTr("After a Linux meeting")
                trigger: "meeting"
                keyword: "Linux"
                minutes: 0
                question: qsTr("Check the latest Firefox and Chromium release notes for changes affecting Linux. Link to the sources.")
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
            const rows = status === 6 ? week.days[week.selectedDay].rows : routineScheduler.routines
            return rows.filter(row => {
                const active = row.state === "running" || ((row.next > 0 || row.trigger) && !row.paused)
                if ((status === 1 && !active) || (status === 2 && !row.paused)
                        || (status === 3 && (active || row.paused))
                        || (status === 4 && (!row.pendingId || row.queued)) || (status === 5 && !row.trigger))
                    return false
                return !query || row.name.toLocaleLowerCase().includes(query)
                    || row.question.toLocaleLowerCase().includes(query)
                    || (row.keyword || "").toLocaleLowerCase().includes(query)
                    || (row.companion || "").toLocaleLowerCase().includes(query)
            })
        }
        delegate: Frame {
            id: row
            required property var modelData
            width: list.width
            background: Rectangle {
                radius: 8
                color: row.ListView.isCurrentItem && list.activeFocus ? Qt.alpha(pane.foreground, 0.08) : "transparent"
                border.color: row.ListView.isCurrentItem && list.activeFocus
                    ? pane.foreground : Qt.alpha(pane.foreground, 0.24)
            }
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
                            text: row.modelData.trigger ? pane.agentLabel(row.modelData) : row.modelData.companion || ""
                            textFormat: Text.PlainText
                            opacity: 0.75
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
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
                    objectName: "agentMatch-" + row.modelData.id
                    visible: Boolean(row.modelData.pendingId)
                    Layout.fillWidth: true
                    text: visible && !pane.privateWindow ? pane.matchLabel(row.modelData) : ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    text: row.modelData.question
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    maximumLineCount: row.modelData.pendingId ? 4001 : 3
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    readonly property string firstTime: row.modelData.firstOnDay
                        ? new Date(row.modelData.firstOnDay).toLocaleTimeString(Qt.locale(), Locale.ShortFormat) : ""
                    text: row.modelData.runsOnDay > 1
                        ? qsTr("%1 runs · First at %2").arg(row.modelData.runsOnDay).arg(firstTime)
                        : row.modelData.firstOnDay ? qsTr("Scheduled for %1").arg(firstTime)
                        : row.modelData.state === "running" ? qsTr("Running")
                        : row.modelData.paused ? qsTr("Paused")
                        : row.modelData.queued ? qsTr("Queued for automatic research")
                        : row.modelData.pendingId ? qsTr("Ready for review")
                        : row.modelData.trigger && row.modelData.state === "ready" ? qsTr("Watching for matches") :
                        row.modelData.next > 0
                            ? qsTr("%1 · Next run %2").arg(pane.stateLabel(row.modelData.state))
                                .arg(new Date(row.modelData.next).toLocaleString(Qt.locale(), Locale.ShortFormat))
                            : pane.stateLabel(row.modelData.state)
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 4
                    ToolButton {
                        objectName: "runRoutine-" + row.modelData.id
                        text: row.modelData.pendingId ? qsTr("Run research") : qsTr("Run now")
                        enabled: !routineScheduler.running
                        onClicked: if (pane.shell.requireProvider()) routineScheduler.runNow(row.modelData.id)
                    }
                    ToolButton {
                        objectName: "dismissMatch-" + row.modelData.id
                        visible: Boolean(row.modelData.pendingId)
                        text: qsTr("Dismiss")
                        onClicked: routineScheduler.dismiss(row.modelData.id)
                    }
                    ToolButton {
                        visible: Boolean(row.modelData.pendingId) && row.modelData.trigger !== "task"
                        text: row.modelData.trigger === "calendar" ? qsTr("Upcoming") : qsTr("View meeting")
                        onClicked: {
                            const rule = row.modelData
                            if (rule.trigger === "calendar") {
                                pane.shell.showCalendar()
                            } else if (rule.trigger === "followUp") {
                                const task = meetings.tasks.find(item => item.id === rule.pendingId)
                                if (task)
                                    pane.shell.openAgentSource(task.meetingId, task.text)
                            } else {
                                pane.shell.openAgentSource(rule.pendingId, rule.keyword)
                            }
                        }
                    }
                    ToolButton {
                        text: row.modelData.paused ? qsTr("Resume") : qsTr("Pause")
                        enabled: (row.modelData.next > 0 || Boolean(row.modelData.trigger)) && row.modelData.state !== "running"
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
                text: filter.currentIndex === 6 && !search.text.trim()
                    ? qsTr("No runs scheduled for this day.") : qsTr("No matching routines.")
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
        background: DialogSurface {}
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
        objectName: "removeRoutineDialog"
        background: DialogSurface {}
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent && parent.width > 30 ? Math.min(380, parent.width - 30) : 380
        // Measure the wrapped name only once there is a routine to remove.
        height: pane.pendingRemoval ? removalText.implicitHeight + topPadding + bottomPadding
                + implicitHeaderHeight + implicitFooterHeight + 2 * spacing : 0
        modal: true
        title: pane.pendingRemoval?.trigger ? qsTr("Remove agent") : qsTr("Remove routine")
        standardButtons: Dialog.Yes | Dialog.No
        contentItem: Label {
            id: removalText
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: pane.pendingRemoval?.trigger ? qsTr("Stop watching and remove “%1”?").arg(pane.pendingRemoval.name)
                : qsTr("Remove “%1” from the schedule?").arg(pane.pendingRemoval?.name || "")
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
        background: DialogSurface {}
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? Math.min(480, parent.width - 30) : 480
        modal: true
        objectName: "routineEditor"
        property bool isAgent: false
        title: isAgent ? (pane.editing ? qsTr("Edit agent") : qsTr("New agent"))
            : pane.editing ? qsTr("Edit routine") : qsTr("Schedule research")
        footer: DialogButtonBox {
            Button {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                objectName: "saveRoutine"
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                highlighted: true
                text: pane.editing ? qsTr("Save changes") : addRoutine.isAgent ? qsTr("Create agent")
                    : pane.shell.setupDeferred ? qsTr("Set up AI") : qsTr("Schedule")
                enabled: !pane.privateWindow && Boolean(nameField.text.trim() && questionField.text.trim())
                onClicked: {
                    const minutes = pane.intervals[interval.currentIndex]
                    const row = pane.editing
                    if (!addRoutine.isAgent && !row && !pane.shell.requireProvider())
                        return
                    const saved = addRoutine.isAgent
                        ? routineScheduler.saveAgent(row?.id || "", nameField.text, questionField.text,
                                                     pane.triggers[triggerPicker.currentIndex], keywordField.text,
                                                     automatic.checked && !triggerPicker.calendar)
                        : row
                        ? routineScheduler.edit(row.id, nameField.text, questionField.text, row.next,
                                                addRoutine.nextTime, minutes)
                        : routineScheduler.add(nameField.text, questionField.text, new Date(addRoutine.nextTime), minutes)
                    if (saved) {
                        search.clear()
                        filter.currentIndex = 0
                        addRoutine.close()
                    } else {
                        scheduleMessage.text = addRoutine.isAgent ? qsTr("Could not save this agent. Check your settings and try again.")
                            : qsTr("Could not save this routine. Check its schedule and try again.")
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
            running: addRoutine.opened && !addRoutine.isAgent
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
                    visible: !pane.editing && !addRoutine.isAgent
                    text: qsTr("Waypoint runs public web research while the browser is open and saves the result in Reports.")
                    wrapMode: Text.Wrap
                }
                TextField {
                    id: nameField
                    objectName: "routineName"
                    Layout.topMargin: 8
                    Layout.fillWidth: true
                    placeholderText: addRoutine.isAgent ? qsTr("Agent name") : qsTr("Routine name")
                    maximumLength: 120
                }
                ComboBox {
                    id: triggerPicker
                    readonly property bool calendar: pane.triggers[currentIndex] === "calendar"
                    onCalendarChanged: if (calendar) automatic.checked = false
                    objectName: "agentTrigger"
                    visible: addRoutine.isAgent
                    Layout.fillWidth: true
                    model: pane.triggerNames
                    Accessible.name: qsTr("Watch for")
                }
                TextField {
                    id: keywordField
                    objectName: "agentKeyword"
                    visible: addRoutine.isAgent
                    Layout.fillWidth: true
                    maximumLength: 120
                    placeholderText: triggerPicker.calendar ? qsTr("Event title contains (optional)")
                        : triggerPicker.currentIndex === 0 ? qsTr("Title or transcript contains (optional)")
                        : qsTr("Task contains (optional)")
                }
                TextArea {
                    id: questionField
                    objectName: "routineQuestion"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 90
                    placeholderText: addRoutine.isAgent ? qsTr("What should the agent research online?")
                        : qsTr("What should the companion research?")
                    wrapMode: TextEdit.Wrap
                    onTextChanged: if (length > 4000) remove(4000, length)
                }
                CheckBox {
                    id: automatic
                    objectName: "agentAutomatic"
                    visible: addRoutine.isAgent && !triggerPicker.calendar
                    enabled: Boolean(pane.provider)
                    Layout.fillWidth: true
                    text: pane.provider ? qsTr("Run automatically with %1").arg(agentProviders.activeProviderName)
                        : qsTr("Set up AI to allow automatic runs")
                    Connections {
                        target: pane
                        function onProviderChanged() { automatic.checked = false }
                    }
                }
                Label {
                    visible: addRoutine.isAgent && triggerPicker.calendar
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Link a calendar file under Meetings → Upcoming. Calendar matches always wait for review.")
                }
                Label {
                    visible: addRoutine.isAgent
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Matching stays on this device. Only the saved question is used for public web research.")
                        + " " + (automatic.checked
                            ? qsTr("Uses your provider allowance up to once an hour. Extra matches wait for review.")
                            : qsTr("Review each suggestion before running research."))
                        + (pane.editing?.pendingId ? " " + qsTr("Saving clears the current suggestion.") : "")
                }
                CheckBox {
                    id: keepTime
                    objectName: "keepRoutineTime"
                    visible: Boolean(pane.editing) && !addRoutine.isAgent
                    text: pane.editing?.next ? qsTr("Keep the scheduled time") : qsTr("Leave unscheduled")
                }
                RowLayout {
                    visible: !keepTime.checked && !addRoutine.isAgent
                    Label { text: qsTr("Starts in minutes") }
                    SpinBox { id: delayField; from: 1; to: 10080; value: 5; editable: true }
                }
                ComboBox {
                    id: interval
                    objectName: "routineInterval"
                    visible: !addRoutine.isAgent && addRoutine.nextTime > 0
                    Layout.fillWidth: true
                    model: pane.frequencies
                }
                Label {
                    objectName: "nextRoutineTime"
                    visible: !addRoutine.isAgent && addRoutine.nextTime > 0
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
