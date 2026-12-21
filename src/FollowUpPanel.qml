import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

GridLayout {
    id: panel
    required property var recorder
    required property var shell
    property bool completed: false
    property bool expanded: false
    property string selectedMeeting: ""
    readonly property var openTasks: recorder.tasks.filter(task => !task.done)
    readonly property var doneTasks: recorder.tasks.filter(task => task.done)
    readonly property var shown: completed ? doneTasks : openTasks
    readonly property var briefings: recorder.entries.filter(entry => entry.keyPoints?.length && !entry.dictation)
    readonly property var meeting: briefings.find(entry => entry.id === selectedMeeting) || briefings[0]
    readonly property color secondary: Qt.alpha(theme.foreground, 0.72)
    columns: width < 610 ? 1 : 2
    columnSpacing: 14
    rowSpacing: 14

    component Card: Rectangle {
        default property alias childrenList: column.data
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 360
        Layout.fillHeight: true
        color: panel.shell.surface
        border.color: panel.shell.edge
        radius: 12
        implicitHeight: column.implicitHeight + 24
        ColumnLayout {
            id: column
            x: 16
            y: 12
            width: parent.width - 32
            spacing: 6
        }
    }

    Card {
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Tasks (%1)").arg(panel.openTasks.length)
                font.pixelSize: 17
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            ToolButton {
                objectName: "showCompletedTasks"
                Layout.preferredHeight: 40
                text: panel.completed ? qsTr("Open") : qsTr("Done (%1)").arg(panel.doneTasks.length)
                visible: panel.completed || panel.doneTasks.length > 0
                onClicked: {
                    panel.expanded = false
                    panel.completed = !panel.completed
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: draft
                objectName: "newDashboardTask"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                placeholderText: qsTr("Add a task")
                maximumLength: 240
                onAccepted: add.click()
            }
            ToolButton {
                id: add
                objectName: "addDashboardTask"
                text: qsTr("Add")
                enabled: Boolean(draft.text.trim())
                onClicked: {
                    if (panel.recorder.addTask(draft.text)) {
                        draft.clear()
                        panel.completed = false
                    }
                }
            }
        }
        Label {
            visible: !panel.shown.length
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: panel.secondary
            text: panel.completed ? qsTr("No completed tasks.") : qsTr("Meeting follow-ups will appear here for review.")
        }
        Repeater {
            model: panel.expanded ? panel.shown : panel.shown.slice(0, 3)
            delegate: RowLayout {
                id: row
                required property var modelData
                required property int index
                readonly property var source: modelData.meetingId
                    ? panel.recorder.entries.find(entry => entry.id === modelData.meetingId) : null
                Layout.fillWidth: true
                spacing: 4
                CheckBox {
                    objectName: "dashboardTask-" + row.index
                    checked: row.modelData.done
                    Accessible.name: row.modelData.text
                    onToggled: panel.recorder.setTaskDone(row.modelData.id, checked)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: row.modelData.text
                        wrapMode: Text.Wrap
                        font.strikeout: row.modelData.done
                    }
                    Label {
                        visible: Boolean(row.source)
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("Suggested · %1").arg(row.source?.title || "")
                        color: panel.secondary
                        elide: Text.ElideRight
                        font.pixelSize: 12
                    }
                }
                ToolButton {
                    objectName: "taskSource-" + row.index
                    visible: Boolean(row.source)
                    text: "↗"
                    Accessible.name: qsTr("Open source meeting")
                    onClicked: panel.shell.openAgentSource(row.modelData.meetingId, row.modelData.text)
                }
                ToolButton {
                    objectName: "taskOptions-" + row.index
                    text: "⋯"
                    Accessible.name: qsTr("Task options")
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    onClicked: options.open()
                    Menu {
                        id: options
                        MenuItem {
                            objectName: "skillFromTask-" + row.index
                            text: qsTr("Create skill")
                            onTriggered: panel.shell.openSkills({
                                title: row.modelData.text.slice(0, 100),
                                goal: row.modelData.text, mode: "ask"
                            })
                        }
                        MenuItem {
                            text: qsTr("Remove task")
                            onTriggered: panel.recorder.removeTask(row.modelData.id)
                        }
                    }
                }
            }
        }
        ToolButton {
            visible: panel.shown.length > 3
            text: panel.expanded ? qsTr("Show less") : qsTr("Show all (%1)").arg(panel.shown.length)
            onClicked: panel.expanded = !panel.expanded
        }
    }

    Card {
        Label {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Key points")
            font.pixelSize: 17
            font.weight: Font.DemiBold
        }
        ComboBox {
            id: source
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: panel.briefings.length > 1
            model: panel.briefings
            textRole: "title"
            currentIndex: panel.briefings.findIndex(entry => entry.id === panel.meeting?.id)
            onActivated: panel.selectedMeeting = panel.briefings[currentIndex].id
        }
        Label {
            visible: panel.briefings.length === 1
            Layout.fillWidth: true
            text: panel.meeting?.title || ""
            color: panel.secondary
            textFormat: Text.PlainText
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            visible: !panel.meeting
            text: !panel.recorder.modelPath ? qsTr("Choose a local speech model to turn recordings into notes and tasks.")
                : panel.recorder.autoTranscribe ? qsTr("Stop and save a recording to see short points from its transcript.")
                : qsTr("Transcribe a meeting to see its key points here.")
            color: panel.secondary
            wrapMode: Text.Wrap
        }
        Repeater {
            model: panel.meeting?.keyPoints || []
            delegate: RowLayout {
                required property string modelData
                required property int index
                Layout.fillWidth: true
                Label {
                    text: "•"
                    color: theme.accent
                    Layout.alignment: Qt.AlignTop
                }
                Label {
                    objectName: "meetingPoint-" + parent.index
                    Layout.fillWidth: true
                    text: parent.modelData
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }
        ToolButton {
            visible: Boolean(panel.meeting)
            text: qsTr("Open meeting")
            onClicked: panel.shell.openDashboardMeeting(panel.meeting.id)
        }
        ToolButton {
            visible: !panel.meeting
            enabled: panel.recorder.state === "idle"
            text: qsTr("Speech settings")
            onClicked: panel.shell.openSpeechSettings()
        }
    }
}
