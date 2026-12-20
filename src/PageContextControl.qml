import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: control
    required property var pages
    required property bool operating
    property alias checked: toggle.checked
    readonly property string summary: pages.map(page => page.title).join(" · ")
    visible: pages.length > 0
    spacing: 4

    CheckBox {
        id: toggle
        objectName: "includePageContext"
        visible: !control.operating
        text: !checked ? (control.pages.length > 1
            ? qsTr("Include both visible pages") : qsTr("Include the visible page"))
            : qsTr("Sharing")
        Accessible.name: checked ? qsTr("Sharing %1").arg(control.summary) : text
        rightPadding: 2
    }

    Label {
        visible: control.operating
        text: qsTr("Operate on")
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        spacing: 1
        visible: control.operating || toggle.checked
        Repeater {
            model: control.pages
            delegate: Label {
                required property int index
                required property var modelData
                objectName: "contextPageTitle-" + index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: modelData.title
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: 13
                ToolTip.visible: hover.hovered
                ToolTip.text: text.replace(/&/g, "&amp;").replace(/</g, "&lt;")
                HoverHandler { id: hover }
            }
        }
    }

    ToolButton {
        objectName: "removeVisiblePages"
        visible: !control.operating && toggle.checked
        text: "×"
        Accessible.name: qsTr("Remove visible pages from the message")
        ToolTip.visible: hovered || activeFocus
        ToolTip.text: Accessible.name
        onClicked: toggle.checked = false
    }
}
