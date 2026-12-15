import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: pane
    required property var shell
    required property var agent
    property string selectedId: ""
    property var preview: ({})
    property string status: ""
    spacing: 8

    function refresh() {
        const rows = chatHistory.search(filter.text, archived.checked)
        chats.model = rows
        if (selectedId && !rows.some(entry => entry.id === selectedId))
            selectedId = ""
        preview = selectedId ? chatHistory.chat(selectedId) : {}
    }

    function changeArchive() {
        const id = selectedId
        const archive = !preview.archived
        if (archive)
            agent.delegations.pause(agent.delegations.forChat(id))
        if (archive && agent.chatId === id)
            agent.persistDraft()
        if (!chatHistory.setArchived(id, archive)) {
            status = qsTr("Could not save this chat to the profile.")
            return
        }
        if (archive && agent.chatId === id)
            agent.openChat("", false)
        status = archive ? qsTr("Chat archived.") : qsTr("Chat restored.")
    }

    function removeChat() {
        if (!chatHistory.remove(confirmation.chatId)) {
            status = qsTr("Could not delete the chat.")
            return
        }
        agent.delegations.pause(agent.delegations.forChat(confirmation.chatId))
        agent.forgetChat(confirmation.chatId)
        shell.releaseChatPages(confirmation.chatId)
        workspace.forgetDelegations(confirmation.chatId, true)
        status = qsTr("Chat deleted.")
    }

    onSelectedIdChanged: preview = selectedId ? chatHistory.chat(selectedId) : {}
    Component.onCompleted: refresh()
    Connections {
        target: chatHistory
        function onChanged() { pane.refresh() }
    }

    RowLayout {
        Layout.fillWidth: true
        TextField {
            id: filter
            objectName: "chatFilter"
            Layout.fillWidth: true
            placeholderText: qsTr("Search chats")
            onTextChanged: pane.refresh()
        }
        CheckBox {
            id: archived
            objectName: "archivedChats"
            text: qsTr("Archived")
            onToggled: pane.refresh()
        }
    }

    ListView {
        id: chats
        objectName: "chatList"
        Layout.fillHeight: true
        Layout.fillWidth: true
        Layout.minimumHeight: 56
        Layout.preferredHeight: 170
        clip: true
        delegate: ItemDelegate {
            required property var modelData
            objectName: "chatRow"
            width: chats.width
            text: modelData.pinned ? qsTr("Pinned · %1").arg(modelData.title) : modelData.title
            highlighted: pane.selectedId === modelData.id
            onClicked: {
                pane.selectedId = modelData.id
                pane.status = ""
            }
            onDoubleClicked: if (!archived.checked) shell.resumeChat(modelData.id)
        }
        Label {
            anchors.centerIn: parent
            visible: chats.count === 0
            text: qsTr("No matching chats.")
        }
    }

    ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: 210
        visible: Boolean(pane.selectedId)
        contentWidth: availableWidth
        TextArea {
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            text: (pane.preview.turns || []).map(turn =>
                (turn.role === "user" ? qsTr("You") : qsTr("Companion")) + "\n" + turn.text)
                .concat(pane.preview.draft ? [qsTr("Draft") + "\n" + pane.preview.draft] : []).join("\n\n")
        }
    }

    RowLayout {
        visible: Boolean(pane.selectedId)
        Button {
            objectName: "resumeChat"
            visible: !archived.checked
            enabled: agent.canSwitchChat
            text: qsTr("Open chat")
            onClicked: shell.resumeChat(pane.selectedId)
        }
        Button {
            objectName: "archiveChat"
            enabled: agent.canSwitchChat
            text: archived.checked ? qsTr("Restore chat") : qsTr("Archive chat")
            onClicked: pane.changeArchive()
        }
        ToolButton {
            text: "⋯"
            Accessible.name: qsTr("Chat actions")
            enabled: agent.canSwitchChat
            onClicked: actions.open()
            Menu {
                id: actions
                MenuItem {
                    text: pane.preview.pinned ? qsTr("Unpin chat") : qsTr("Pin chat")
                    onTriggered: if (!chatHistory.setPinned(pane.selectedId, !pane.preview.pinned))
                        pane.status = qsTr("Could not save this chat to the profile.")
                }
                MenuItem { text: qsTr("Rename chat"); onTriggered: rename.open() }
                MenuItem {
                    text: qsTr("Delete chat")
                    onTriggered: {
                        confirmation.chatId = pane.selectedId
                        confirmation.chatTitle = pane.preview.title
                        confirmation.open()
                    }
                }
            }
        }
    }
    Label {
        Layout.fillWidth: true
        visible: Boolean(pane.status)
        text: pane.status
        wrapMode: Text.Wrap
    }

    Item {
        Dialog {
            id: confirmation
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(430, shell.width - 30)
            property string chatId: ""
            property string chatTitle: ""
            title: qsTr("Delete chat")
            modal: true
            standardButtons: Dialog.Yes | Dialog.Cancel
            onAccepted: pane.removeChat()
            Label {
                text: qsTr("Delete “%1” and its messages from this profile?").arg(confirmation.chatTitle)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
        }
        Dialog {
            id: rename
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(430, shell.width - 30)
            title: qsTr("Rename chat")
            modal: true
            standardButtons: Dialog.Save | Dialog.Cancel
            onOpened: {
                titleField.text = pane.preview.title
                titleField.selectAll()
                titleField.forceActiveFocus()
            }
            onAccepted: if (!chatHistory.rename(pane.selectedId, titleField.text))
                pane.status = qsTr("Could not save this chat to the profile.")
            TextField {
                id: titleField
                maximumLength: 100
                placeholderText: qsTr("Chat title")
                onAccepted: rename.accept()
            }
        }
    }
}
