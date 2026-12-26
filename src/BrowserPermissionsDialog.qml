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
    property bool safePreview: false
    readonly property bool operateTask: timing.currentIndex === 1 && agent.mode === "operate"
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
    readonly property bool isAutonomous: actions.every(action =>
        (operateTask && action.key === "worker_link") || ["allow", "block"].includes(choices[action.key]))
        && actions.some(action => (!operateTask || action.key !== "worker_link") && choices[action.key] === "allow")
    anchors.centerIn: parent
    width: Math.min(540, shell.width - 30)
    title: safePreview ? qsTr("Allow safe steps for this task?") : qsTr("Browser permissions")
    modal: true
    // Material elevation can leave the popup transparent with software rendering.
    Overlay.modal: Rectangle { color: "#99000000" }
    background: Rectangle {
        radius: 24
        color: theme.background
        border.color: editor.shell.edge
    }

    function applyAutonomousPreset() {
        choices = workspace.autonomousPermissions(choices, !operateTask)
        notice = ""
    }

    function showFor(thisTask, previewSafeSteps = false) {
        taskAvailable = agent.running
        safePreview = thisTask && taskAvailable && previewSafeSteps
        taskChat = agent.chatId
        taskGeneration = agent.generation
        timing.currentIndex = thisTask && taskAvailable ? 1 : 0
        reload()
        if (safePreview)
            applyAutonomousPreset()
        scrollView.contentItem.contentY = 0
        open()
    }

    function reload() {
        choices = timing.currentIndex === 1 ? agent.taskPermissions : shell.browserPermissions
        notice = ""
    }

    function apply() {
        if (safePreview || timing.currentIndex === 1) {
            if (taskChat !== agent.chatId || taskGeneration !== agent.generation || !agent.setTaskPermissions(choices, safePreview)) {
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
                    visible: editor.taskAvailable && !editor.safePreview
                    Layout.fillWidth: true
                    model: editor.taskAvailable ? [qsTr("New tasks"), qsTr("This task")] : [qsTr("New tasks")]
                    Accessible.name: qsTr("Apply permissions to")
                    onActivated: editor.reload()
                }
                Label {
                    objectName: "operatePermissionSites"
                    visible: editor.operateTask
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: agent.approvedSites.length
                        ? qsTr("Approved sites for this task: %1").arg(agent.approvedSites.join(", "))
                        : qsTr("No sites approved yet. Each new site needs your approval.")
                }
                Label {
                    visible: editor.operateTask
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("New sites, form submissions and sensitive controls still need review. Blocked actions stay blocked. These choices end with this task.")
                }
                Label {
                    visible: editor.safePreview
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Applying these choices runs the pending step only if it qualifies.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: !editor.safePreview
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
                        readonly property bool locked: editor.safePreview && agent.taskPermissions[modelData.key] === "block"
                        Layout.fillWidth: true
                        visible: !(editor.operateTask && modelData.key === "worker_link")
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.label
                            wrapMode: Text.Wrap
                        }
                        Label {
                            visible: row.locked
                            text: qsTr("Block")
                            font.weight: Font.DemiBold
                            rightPadding: 16
                        }
                        ComboBox {
                            objectName: "browserPermission-" + row.modelData.key
                            enabled: !row.locked
                            visible: enabled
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
                    visible: !editor.operateTask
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
                visible: !editor.safePreview
                text: qsTr("Reset choices")
                onClicked: editor.choices = workspace.defaultBrowserPermissions()
            }
            Item { Layout.fillWidth: true }
            Button { objectName: "cancelBrowserPermissions"; text: qsTr("Cancel"); onClicked: editor.close() }
            Button {
                objectName: "applyBrowserPermissions"
                flat: true
                highlighted: true
                text: editor.safePreview ? qsTr("Apply to this task") : qsTr("Apply")
                onClicked: editor.apply()
            }
        }
    }
}
