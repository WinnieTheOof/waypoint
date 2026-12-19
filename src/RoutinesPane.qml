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

    function openDraft(question) {
        if (privateWindow || !shell.requireProvider())
            return
        const title = question.trim().split("\n")[0]
        editing = null
        keepTime.checked = false
        delayField.value = 5
        interval.currentIndex = 0
        nameField.text = title.slice(0, 100)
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
            font.pixelSize: 19
            font.weight: Font.DemiBold
            Layout.fillWidth: true
        }
        Button {
            visible: !pane.privateWindow
            text: qsTr("New routine")
            onClicked: pane.openDraft("")
        }
        Button {
            visible: routineScheduler.running
            text: qsTr("Stop routine")
            onClicked: routineScheduler.stop()
        }
    }
    Label {
        Layout.fillWidth: true
        visible: Boolean(text)
        text: pane.privateWindow ? qsTr("Routines are available in your regular browser profile.")
            : pane.shell.setupDeferred ? qsTr("Research routines wait until you set up an AI provider.")
            : routineScheduler.notice
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    RowLayout {
        Layout.fillWidth: true
        visible: !pane.privateWindow && routineScheduler.routines.length > 0
        TextField {
            id: search
            objectName: "routineSearch"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            placeholderText: qsTr("Search names and questions")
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

    ListView {
        id: list
        objectName: "routineResults"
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
            })
        }
        delegate: Frame {
            id: row
            required property var modelData
            width: list.width
            ColumnLayout {
                anchors.fill: parent
                Label {
                    Layout.fillWidth: true
                    text: row.modelData.name
                    textFormat: Text.PlainText
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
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
                    text: row.modelData.paused ? qsTr("Paused") :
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
            visible: list.count === 0 && !pane.privateWindow
            Label {
                text: routineScheduler.routines.length ? qsTr("No matching routines.") : qsTr("No routines scheduled.")
            }
            Button {
                Layout.alignment: Qt.AlignHCenter
                visible: routineScheduler.routines.length > 0
                text: qsTr("Clear filters")
                onClicked: {
                    search.clear()
                    filter.currentIndex = 0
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
                text: pane.editing ? qsTr("Save changes") : qsTr("Schedule")
                enabled: Boolean(nameField.text.trim() && questionField.text.trim())
                onClicked: {
                    const minutes = pane.intervals[interval.currentIndex]
                    const row = pane.editing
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
                    visible: addRoutine.nextTime > 0
                    Layout.fillWidth: true
                    model: [qsTr("Once"), qsTr("Every hour"), qsTr("Every 24 hours"), qsTr("Every week")]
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
