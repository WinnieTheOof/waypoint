import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "sessionRecoveryDialog"
    property var entries: []
    property int selectedCount: entries.length
    signal chosen(var tabs)

    title: qsTr("Restore your tabs?")
    modal: true
    focus: true
    closePolicy: Popup.NoAutoClose
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 32)
    height: Math.min(parent.height - 32, 240 + entries.length * 48)

    function finish(restore) {
        const selected = []
        if (restore) {
            for (let i = 0; i < rows.count; ++i) {
                if (rows.itemAt(i).checked)
                    selected.push(entries[i])
            }
        }
        close()
        chosen(selected)
        entries = []
    }

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Waypoint closed unexpectedly. Uncheck any page that may have caused the problem, or start with a fresh window.")
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            Column {
                width: parent.width
                Repeater {
                    id: rows
                    model: dialog.entries
                    delegate: CheckBox {
                        required property int index
                        required property var modelData
                        objectName: "recoverTab-" + index
                        width: parent.width
                        checked: true
                        text: modelData.url
                        onToggled: dialog.selectedCount += checked ? 1 : -1
                        contentItem: Label {
                            leftPadding: parent.indicator.width + parent.spacing
                            text: parent.text
                            textFormat: Text.PlainText
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                        ToolTip.visible: hovered && contentItem.truncated
                        ToolTip.text: text
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "discardSession"
                text: qsTr("Start fresh")
                onClicked: dialog.finish(false)
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "restoreSession"
                text: qsTr("Restore selected (%1)").arg(dialog.selectedCount)
                highlighted: true
                enabled: dialog.selectedCount > 0
                onClicked: dialog.finish(true)
            }
        }
    }
}
