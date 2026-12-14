import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: editor
    required property var shell
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(390, shell.width - 30)
    modal: true
    standardButtons: Dialog.Ok | Dialog.Cancel
    property string mode: "new"
    property int targetId: -1
    readonly property var colors: [
        { name: qsTr("Teal"), value: "#58a99b" },
        { name: qsTr("Blue"), value: "#638fdb" },
        { name: qsTr("Plum"), value: "#ac7bc0" },
        { name: qsTr("Amber"), value: "#d69b58" },
        { name: qsTr("Slate"), value: "#8394ab" }
    ]
    title: mode === "new" ? qsTr("New tab group") : mode === "edit" ? qsTr("Edit tab group") : qsTr("Move to tab group")

    function createFor(tabId) {
        mode = "new"
        targetId = tabId
        open()
    }

    function edit(groupId) {
        mode = "edit"
        targetId = groupId
        open()
    }

    function moveTab(tabId) {
        mode = "move"
        targetId = tabId
        open()
    }

    function updateConfirm() {
        const confirm = standardButton(Dialog.Ok)
        if (confirm)
            confirm.enabled = mode === "move" ? groupChoice.currentIndex >= 0 : Boolean(nameField.text.trim())
    }

    onOpened: {
        if (mode === "move") {
            groupChoice.currentIndex = groupChoice.count ? 0 : -1
            groupChoice.forceActiveFocus()
        } else {
            const group = mode === "edit" ? shell.tabGroup(targetId) : null
            nameField.text = group?.name || ""
            colorChoice.currentIndex = Math.max(0, colorChoice.indexOfValue(group?.color || ""))
            nameField.selectAll()
            nameField.forceActiveFocus()
        }
        updateConfirm()
    }

    onAccepted: {
        if (mode === "move")
            shell.changeTabGroup(targetId, groupChoice.currentValue)
        else if (mode === "edit" && nameField.text.trim())
            shell.updateTabGroup(targetId, { name: nameField.text.trim(), color: colorChoice.currentValue })
        else if (mode === "new")
            shell.addTabGroup(targetId, nameField.text, colorChoice.currentValue)
    }

    ColumnLayout {
        width: parent.width
        TextField {
            id: nameField
            objectName: "tabGroupName"
            Layout.fillWidth: true
            visible: editor.mode !== "move"
            maximumLength: 40
            placeholderText: qsTr("Group name")
            onTextChanged: if (editor.opened) editor.updateConfirm()
            onAccepted: if (text.trim()) editor.accept()
        }
        RowLayout {
            visible: editor.mode !== "move"
            Layout.fillWidth: true
            Rectangle {
                implicitWidth: 12
                implicitHeight: 12
                radius: 6
                color: colorChoice.currentValue || "transparent"
            }
            ComboBox {
                id: colorChoice
                Layout.fillWidth: true
                Accessible.name: qsTr("Group color")
                model: editor.colors
                textRole: "name"
                valueRole: "value"
            }
        }
        ComboBox {
            id: groupChoice
            objectName: "destinationTabGroup"
            visible: editor.mode === "move"
            Layout.fillWidth: true
            Accessible.name: qsTr("Tab group")
            model: editor.shell.tabGroups
            textRole: "name"
            valueRole: "id"
            onCurrentIndexChanged: if (editor.opened) editor.updateConfirm()
        }
    }
}
