import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ListView {
    id: picker
    objectName: "mentionPicker"
    required property TextArea composer
    required property var lookup
    property string dismissed: ""
    readonly property var token: {
        const before = composer.text.slice(0, composer.cursorPosition)
        const match = /(^|\s|\()@([^\s@()]{0,80})$/.exec(before)
        return match ? { key: before, start: before.length - match[2].length - 1,
            end: before.length, query: match[2].toLowerCase() } : null
    }
    readonly property var choices: enabled && composer.activeFocus && token && token.key !== dismissed
        ? lookup(token.query) : []
    signal chosen(var entry, var token)

    visible: choices.length > 0
    Layout.fillWidth: true
    Layout.preferredHeight: Math.min(140, count * 36)
    clip: true
    model: choices
    onChoicesChanged: currentIndex = 0
    onTokenChanged: if (dismissed && token?.key !== dismissed) dismissed = ""
    Accessible.name: qsTr("Mention a tab or chat")

    function dismiss() {
        if (!visible)
            return false
        dismissed = token.key
        return true
    }

    function moveSelection(offset) {
        if (!visible)
            return false
        currentIndex = Math.max(0, Math.min(count - 1, currentIndex + offset))
        positionViewAtIndex(currentIndex, ListView.Contain)
        return true
    }

    function select(index = Math.max(0, currentIndex)) {
        const entry = choices[index]
        if (!visible || !entry || !token)
            return false
        const selected = token
        dismissed = selected.key
        chosen(entry, selected)
        return true
    }

    delegate: ItemDelegate {
        id: row
        required property int index
        required property var modelData
        width: ListView.view.width
        height: 36
        focusPolicy: Qt.NoFocus
        text: modelData.kind === "tab" ? qsTr("Tab · %1").arg(modelData.title) : qsTr("Chat · %1").arg(modelData.title)
        highlighted: ListView.isCurrentItem
        contentItem: Label {
            text: row.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        ToolTip.visible: hovered && Boolean(modelData.page)
        ToolTip.text: modelData.page || ""
        onClicked: picker.select(index)
    }
}
