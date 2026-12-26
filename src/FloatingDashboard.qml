import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: popout
    objectName: "floatingDashboard"
    required property var shell
    required property var agent
    readonly property var openTasks: meetings.tasks.filter(row => !row.done)
    title: qsTr("Waypoint dashboard")
    width: 380
    height: 520
    minimumWidth: 320
    minimumHeight: 240
    transientParent: shell
    flags: Qt.Tool | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowStaysOnTopHint
    color: theme.background
    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground
    visible: true

    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.margins: 12
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 10
            MeetingPanel {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                recorder: meetings
                compact: true
                onShowMeeting: id => {
                    popout.shell.activateBrowser()
                    popout.shell.openDashboardMeeting(id)
                }
                onSetupRequested: {
                    popout.shell.activateBrowser()
                    popout.shell.setupRecording()
                }
            }
            CalendarReminder {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                shell: popout.shell
            }
            Button {
                Layout.fillWidth: true
                visible: routineScheduler.pendingCount > 0
                text: qsTr("Review agent suggestions (%1)").arg(routineScheduler.pendingCount)
                onClicked: {
                    popout.shell.activateBrowser()
                    popout.shell.reviewAgentMatches()
                }
            }
            ActivityPanel {
                shell: popout.shell
                agent: popout.agent
                showEmpty: true
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Tasks (%1)").arg(popout.openTasks.length)
                    font.weight: Font.DemiBold
                    font.pixelSize: 16
                }
                ToolButton {
                    text: qsTr("Search")
                    onClicked: {
                        popout.shell.activateBrowser()
                        popout.shell.openWorkspaceSearch()
                    }
                }
            }
            Repeater {
                model: popout.openTasks.slice(0, 5)
                delegate: CheckBox {
                    required property var modelData
                    required property int index
                    objectName: "floatingTask-" + index
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: modelData.text
                    contentItem: Label {
                        leftPadding: parent.indicator.width + parent.spacing
                        verticalAlignment: Text.AlignVCenter
                        text: parent.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                    onClicked: meetings.setTaskDone(modelData.id, true)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: draft
                    objectName: "floatingTaskDraft"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    maximumLength: 240
                    placeholderText: qsTr("Add a task")
                    onAccepted: add.click()
                }
                ToolButton {
                    id: add
                    enabled: Boolean(draft.text.trim())
                    text: qsTr("Add")
                    onClicked: if (meetings.addTask(draft.text)) draft.clear()
                }
            }
        }
    }
}
