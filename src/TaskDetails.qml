import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: details
    required property var shell
    objectName: "taskDetails"
    property string taskId: ""
    readonly property var task: !shell.privateWindow && taskId
        ? meetings.tasks.find(row => row.id === taskId) : null
    function showTask(id) {
        taskId = id
        if (task)
            open()
    }
    onTaskChanged: if (!task && visible) close()
    onClosed: taskId = ""
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(460, parent.width - 30) : 460
    background: Rectangle { radius: 22; color: details.shell.surface }
    title: qsTr("Task")
    modal: true
    standardButtons: Dialog.Close
    contentItem: ColumnLayout {
        Label {
            objectName: "taskDetailText"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: details.task?.text || ""
        }
        Flow {
            Layout.fillWidth: true
            spacing: 5
            Button {
                objectName: "toggleTaskDone"
                text: details.task?.done ? qsTr("Reopen task") : qsTr("Mark complete")
                onClicked: {
                    meetings.setTaskDone(details.taskId, !details.task.done)
                    details.close()
                }
            }
            ToolButton {
                text: qsTr("Create skill")
                onClicked: {
                    const text = details.task.text
                    details.close()
                    details.shell.openSkills({title: text.slice(0, 100), goal: text, mode: "ask"})
                }
            }
            ToolButton {
                text: qsTr("View meeting")
                visible: Boolean(details.task?.meetingId)
                onClicked: {
                    const task = details.task
                    details.close()
                    details.shell.openAgentSource(task.meetingId, task.text)
                }
            }
        }
    }
}
