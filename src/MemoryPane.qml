import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: pane
    required property var scopes
    property var shell: null
    property string suggestedText: ""
    property string notice: ""
    spacing: 8

    function open(seed = "") {
        suggestedText = seed.trim()
        const owner = suggestedText ? workspace.selectedCompanion : ""
        scope.currentIndex = Math.max(0, scope.indexOfValue(owner))
        loadScope()
    }

    function loadScope() {
        const saved = workspace.memory(scope.currentValue || "")
        editor.text = [saved, suggestedText].filter(Boolean).join("\n\n").slice(0, 4000)
        notice = ""
    }

    Connections {
        target: workspace
        function onMemoryChanged() {
            if (pane.visible && !pane.suggestedText)
                pane.loadScope()
        }
    }

    ComboBox {
        id: scope
        objectName: "memoryScope"
        Layout.fillWidth: true
        model: pane.scopes
        textRole: "label"
        valueRole: "name"
        onActivated: pane.loadScope()
    }

    Label {
        Layout.fillWidth: true
        text: scope.currentValue ? qsTr("Available to this companion.")
            : qsTr("Available to every companion in this profile.")
        wrapMode: Text.Wrap
    }

    ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        TextArea {
            id: editor
            objectName: "memoryText"
            placeholderText: qsTr("Add facts and preferences to reuse in future chats.")
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            onTextChanged: if (length > 4000) remove(4000, length)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Button {
            objectName: "saveMemory"
            text: qsTr("Save memory")
            onClicked: {
                if (workspace.saveMemory(scope.currentValue || "", editor.text)) {
                    pane.suggestedText = ""
                    pane.notice = qsTr("Memory saved.")
                } else {
                    pane.notice = qsTr("Could not save memory.")
                }
            }
        }
        Button {
            objectName: "memoryGetToKnowMe"
            visible: Boolean(pane.shell && !pane.shell.privateWindow)
            text: qsTr("Get to know me")
            onClicked: pane.shell.openProfileOnboarding(false)
        }
        Label {
            Layout.fillWidth: true
            text: pane.notice
            wrapMode: Text.Wrap
        }
    }
}
