import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: card
    required property var shell
    property bool expanded: true
    readonly property var event: !shell.privateWindow && expanded ? meetingCalendar.reminder : ({})
    visible: Boolean(event.id)
    objectName: "calendarReminder"
    color: Qt.alpha(theme.accent, 0.08)
    border.color: Qt.alpha(theme.accent, 0.25)
    radius: 12
    implicitHeight: content.implicitHeight + 12
    RowLayout {
        id: content
        width: parent.width - 16
        anchors.centerIn: parent
        ItemDelegate {
            objectName: "openCalendarReminder"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            padding: 6
            Accessible.name: time.text + " " + title.text
            onClicked: {
                card.shell.activateBrowser()
                card.shell.showCalendar()
            }
            contentItem: ColumnLayout {
                spacing: 3
                Label {
                    id: time
                    text: card.event.start ? qsTr("Starting soon · %1").arg(
                        new Date(card.event.start).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)) : ""
                    color: theme.foreground
                    font.weight: Font.DemiBold
                }
                Label {
                    id: title
                    Layout.fillWidth: true
                    text: card.event.title || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Qt.alpha(theme.foreground, 0.82)
                }
            }
        }
        ToolButton {
            text: "×"
            Accessible.name: qsTr("Dismiss calendar reminder")
            onClicked: meetingCalendar.dismiss(card.event.id)
        }
    }
}
