import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: editor
    objectName: "browserPermissionsDialog"
    required property var shell
    required property var agent
    property var choices: ({})
    property bool taskAvailable: false
    property string taskChat: ""
    property int taskGeneration: -1
    property string notice: ""
    readonly property var actions: [
        { key: "worker_link", label: qsTr("Follow links in worker tabs") },
        { key: "navigate", label: qsTr("Open pages") },
        { key: "switch_tab", label: qsTr("Switch tabs") },
        { key: "scroll", label: qsTr("Scroll pages") },
        { key: "select", label: qsTr("Choose dropdown options") },
        { key: "type", label: qsTr("Type in text fields") },
        { key: "click", label: qsTr("Click buttons and links") }
    ]
    readonly property bool isAutonomous: actions.every(action => (choices[action.key] || "ask") === "allow")
    anchors.centerIn: parent
    width: Math.min(540, shell.width - 30)
    title: qsTr("Browser permissions")
    modal: true

    function applyAutonomousPreset() {
        const next = Object.assign({}, choices)
        for (let i = 0; i < actions.length; i++)
            next[actions[i].key] = "allow"
        choices = next
        notice = ""
    }

    function showFor(thisTask) {
        taskAvailable = agent.running
        taskChat = agent.chatId
        taskGeneration = agent.generation
        timing.currentIndex = thisTask && taskAvailable ? 1 : 0
        reload()
        open()
    }

    function reload() {
        choices = timing.currentIndex === 1 ? agent.taskPermissions : shell.browserPermissions
        notice = ""
    }

    function apply() {
        if (timing.currentIndex === 1) {
            if (taskChat !== agent.chatId || taskGeneration !== agent.generation || !agent.setTaskPermissions(choices)) {
                notice = qsTr("That task has ended. Select New tasks to save a default.")
                return
            }
        } else if (!shell.saveBrowserPermissions(choices)) {
            notice = qsTr("Could not save browser permissions.")
            return
        }
        close()
    }

    contentItem: ColumnLayout {
        spacing: 10
        ScrollView {
            id: scrollView
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(settings.implicitHeight, Math.max(140, editor.shell.height - 200))
            contentWidth: availableWidth
            contentHeight: settings.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            clip: true

            ColumnLayout {
                id: settings
                width: scrollView.availableWidth
                spacing: 8
                ComboBox {
                    id: timing
                    objectName: "browserPermissionsScope"
                    visible: editor.taskAvailable
                    Layout.fillWidth: true
                    model: editor.taskAvailable ? [qsTr("New tasks"), qsTr("This task")] : [qsTr("New tasks")]
                    Accessible.name: qsTr("Apply permissions to")
                    onActivated: editor.reload()
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Allow safe browsing actions without asking each time")
                        wrapMode: Text.Wrap
                        opacity: 0.8
                    }
                    Button {
                        objectName: "autonomousPresetButton"
                        text: qsTr("Autonomous browsing")
                        highlighted: editor.isAutonomous
                        onClicked: editor.applyAutonomousPreset()
                    }
                }
                Repeater {
                    model: editor.actions
                    delegate: RowLayout {
                        id: row
                        required property var modelData
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.label
                            wrapMode: Text.Wrap
                        }
                        ComboBox {
                            objectName: "browserPermission-" + row.modelData.key
                            Layout.minimumWidth: implicitWidth
                            textRole: "label"
                            valueRole: "value"
                            Accessible.name: row.modelData.label
                            model: [
                                { label: qsTr("Ask"), value: "ask" },
                                { label: qsTr("Allow"), value: "allow" },
                                { label: qsTr("Block"), value: "block" }
                            ]
                            currentIndex: Math.max(0, indexOfValue(editor.choices[row.modelData.key] || "ask"))
                            onActivated: editor.choices = Object.assign({}, editor.choices, {
                                [row.modelData.key]: currentValue
                            })
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Automatic navigation can use sites you name or approve. Recognized sensitive controls still ask for review.")
                    wrapMode: Text.Wrap
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: Boolean(editor.notice)
            text: editor.notice
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "resetBrowserPermissions"
                text: qsTr("Reset choices")
                onClicked: editor.choices = workspace.defaultBrowserPermissions()
            }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Cancel"); onClicked: editor.close() }
            Button {
                objectName: "applyBrowserPermissions"
                text: qsTr("Apply")
                onClicked: editor.apply()
            }
        }
    }
}
