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
    property string companionFilterValue: ""
    property var companionOptions: [{ value: "", label: qsTr("All companions") }]
    spacing: 8

    function refresh() {
        const names = chatHistory.companions()
        const options = [{ value: "", label: qsTr("All companions") }]
            .concat(names.map(name => ({ value: name, label: name })))
        companionOptions = options
        if (companionFilterValue && !names.includes(companionFilterValue))
            companionFilterValue = ""
        const nextIndex = Math.max(0, options.findIndex(entry => entry.value === companionFilterValue))
        if (companionFilter.currentIndex !== nextIndex)
            companionFilter.currentIndex = nextIndex
        const rows = chatHistory.searchFiltered(
            filter.text, archived.checked, false, companionFilterValue, unreadOnly.checked, routinesOnly.checked)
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

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        ComboBox {
            id: companionFilter
            objectName: "chatCompanionFilter"
            Layout.fillWidth: true
            Accessible.name: qsTr("Filter by companion")
            model: pane.companionOptions
            textRole: "label"
            valueRole: "value"
            onActivated: {
                pane.companionFilterValue = currentValue || ""
                pane.refresh()
            }
        }
        Button {
            id: unreadOnly
            objectName: "unreadChatsFilter"
            checkable: true
            flat: !checked
            highlighted: checked
            text: chatHistory.unreadCount > 0 ? qsTr("Unread (%1)").arg(chatHistory.unreadCount) : qsTr("Unread")
            onCheckedChanged: pane.refresh()
        }
        Button {
            id: routinesOnly
            objectName: "routineChatsFilter"
            checkable: true
            flat: !checked
            highlighted: checked
            text: qsTr("Routines")
            onCheckedChanged: pane.refresh()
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
            id: row
            required property var modelData
            objectName: "chatRow"
            width: chats.width
            text: modelData.pinned ? qsTr("Pinned · %1").arg(modelData.title) : modelData.title
            highlighted: pane.selectedId === modelData.id
            contentItem: RowLayout {
                spacing: 8
                Rectangle {
                    objectName: "chatUnreadDot"
                    visible: Boolean(row.modelData.unread)
                    implicitWidth: 8
                    implicitHeight: 8
                    radius: 4
                    color: theme.accent
                }
                Label {
                    Layout.fillWidth: true
                    text: row.text
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.bold: Boolean(row.modelData.unread)
                    verticalAlignment: Text.AlignVCenter
                }
                Label {
                    visible: Boolean(row.modelData.companion)
                    Layout.maximumWidth: 140
                    text: row.modelData.companion || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    opacity: 0.72
                    font.pixelSize: 12
                    verticalAlignment: Text.AlignVCenter
                }
                Rectangle {
                    objectName: "chatRoutineBadge"
                    visible: Boolean(row.modelData.routine)
                    radius: 8
                    color: Qt.alpha(theme.accent, 0.18)
                    border.color: Qt.alpha(theme.accent, 0.45)
                    border.width: 1
                    implicitWidth: routineLabel.implicitWidth + 12
                    implicitHeight: routineLabel.implicitHeight + 4
                    Label {
                        id: routineLabel
                        anchors.centerIn: parent
                        text: qsTr("Routine")
                        textFormat: Text.PlainText
                        font.pixelSize: 11
                        color: theme.foreground
                    }
                }
            }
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
                    objectName: "toggleUnreadChat"
                    text: pane.preview.unread ? qsTr("Mark as read") : qsTr("Mark as unread")
                    onTriggered: if (!chatHistory.setUnread(pane.selectedId, !pane.preview.unread))
                        pane.status = qsTr("Could not save this chat to the profile.")
                }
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
