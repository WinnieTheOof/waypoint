import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: card
    required property var shell
    required property var describe
    property bool canHideHistory: false
    readonly property color secondaryText: Qt.alpha(theme.foreground, 0.68)
    required property string heading
    required property var rows
    required property string emptyText
    required property string kind
    property bool showHistory: true
    signal browse()
    signal selected(var entry)
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    Layout.alignment: Qt.AlignTop
    implicitHeight: contents.implicitHeight + 22
    radius: 12
    color: card.shell.surface
    border.color: card.shell.edge

    ColumnLayout {
        id: contents
        x: 10
        y: 8
        width: parent.width - 20
        spacing: 2
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 7
            Label {
                Layout.fillWidth: true
                color: theme.foreground
                font.pixelSize: 16
                font.weight: Font.DemiBold
                text: card.heading
                elide: Text.ElideRight
            }
            ToolButton {
                objectName: card.kind === "activity" ? "toggleRecentActivity" : ""
                visible: card.canHideHistory
                text: card.showHistory ? qsTr("Hide history") : qsTr("Show history")
                onClicked: card.showHistory = !card.showHistory
            }
            ToolButton {
                text: qsTr("View all")
                Accessible.name: card.heading + " · " + text
                onClicked: card.browse()
            }
        }
        Label {
            visible: !card.rows.length
            Layout.fillWidth: true
            Layout.leftMargin: 7
            Layout.rightMargin: 7
            Layout.bottomMargin: 10
            text: card.emptyText
            wrapMode: Text.Wrap
            color: card.secondaryText
        }
        Repeater {
            model: card.rows
            delegate: ItemDelegate {
                required property var modelData
                required property int index
                objectName: "dashboard-" + card.kind + "-" + index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                padding: 8
                Accessible.name: title.text
                onClicked: card.selected(modelData)
                contentItem: ColumnLayout {
                    spacing: 4
                    Label {
                        id: title
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: modelData.routineName || modelData.title || modelData.url || card.heading
                        font.weight: Font.Medium
                        color: theme.foreground
                    }
                    Label {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: card.describe(modelData)
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        color: card.secondaryText
                        font.pixelSize: 13
                    }
                }
            }
        }
    }
}
