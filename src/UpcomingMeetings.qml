import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: upcoming
    required property var shell
    signal setupRecording(string title)
    property string pickerError: ""
    readonly property bool linked: meetingCalendar.connected
    readonly property bool preview: meetingCalendar.previewing
    property string selectedId: ""
    function reveal(id) {
        selectedId = id
        const index = meetingCalendar.events.findIndex(row => row.id === id)
        if (index >= 0)
            agenda.positionViewAtIndex(index, ListView.Beginning)
    }
    onVisibleChanged: {
        if (!visible) {
            selectedId = ""
            calendarPicker.cancel()
            if (preview)
                meetingCalendar.reset()
        }
    }
    Connections {
        target: calendarPicker
        function onFilesSelected(urls) {
            if (upcoming.visible && !upcoming.shell.privateWindow && urls.length === 1)
                meetingCalendar.preview(urls[0])
        }
        function onFailed(message) { upcoming.pickerError = message }
    }

    Label {
        Layout.fillWidth: true
        text: upcoming.linked ? qsTr("Next seven days") : upcoming.preview
            ? qsTr("Calendar preview") : qsTr("See your next meeting")
        font.pixelSize: 17
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        text: upcoming.linked ? qsTr("%1 · Read only · Local time").arg(meetingCalendar.fileName)
            : qsTr("Preview a local .ics file. Once linked, Waypoint checks it every minute and shows a reminder 15 minutes before each meeting. Recording stays off until you start it.")
    }
    Label {
        Layout.fillWidth: true
        visible: Boolean(text)
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        text: upcoming.pickerError || meetingCalendar.error || (meetingCalendar.skipped
            ? qsTr("Skipped unsupported or excess entries (%1).").arg(meetingCalendar.skipped) : "")
    }
    Flow {
        Layout.fillWidth: true
        spacing: 4
        Button {
            objectName: "chooseCalendar"
            visible: !upcoming.linked && !upcoming.preview
            text: qsTr("Choose calendar file")
            onClicked: {
                upcoming.pickerError = ""
                calendarPicker.openCalendar()
            }
        }
        Button {
            objectName: "linkCalendar"
            visible: upcoming.preview
            text: qsTr("Link calendar")
            enabled: !meetingCalendar.busy && !meetingCalendar.error
            onClicked: meetingCalendar.confirm()
        }
        ToolButton {
            visible: upcoming.linked
            text: qsTr("New agent")
            onClicked: upcoming.shell.prepareCalendarAgent()
        }
        ToolButton {
            visible: upcoming.linked
            text: qsTr("Refresh")
            enabled: !meetingCalendar.busy
            onClicked: meetingCalendar.refresh()
        }
        ToolButton {
            objectName: "disconnectCalendar"
            visible: upcoming.linked || upcoming.preview
            text: upcoming.linked ? qsTr("Disconnect") : qsTr("Cancel")
            onClicked: meetingCalendar.reset()
        }
    }
    Label {
        Layout.fillWidth: true
        visible: upcoming.preview
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        text: qsTr("Previewing %1. Linking saves its path in this profile.").arg(meetingCalendar.fileName)
    }
    Label {
        Layout.fillWidth: true
        visible: meetingCalendar.busy || ((upcoming.linked || upcoming.preview)
            && !meetingCalendar.events.length && !meetingCalendar.error)
        text: meetingCalendar.busy ? qsTr("Reading calendar…") : qsTr("No upcoming timed events in the next seven days.")
        wrapMode: Text.Wrap
    }
    ListView {
        id: agenda
        objectName: "calendarEvents"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 8
        model: upcoming.shell.privateWindow ? [] : meetingCalendar.events
        delegate: Rectangle {
            id: row
            required property var modelData
            width: ListView.view.width
            implicitHeight: fields.implicitHeight + 20
            radius: 12
            color: row.modelData.due ? Qt.alpha(theme.accent, 0.08) : upcoming.shell.surface
            border.color: row.modelData.id === upcoming.selectedId ? theme.accent
                : row.modelData.due ? Qt.alpha(theme.accent, 0.3) : upcoming.shell.edge
            RowLayout {
                id: fields
                width: parent.width - 24
                anchors.centerIn: parent
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 4
                    Label {
                        Layout.fillWidth: true
                        text: Qt.formatDateTime(new Date(row.modelData.start), "ddd, d MMM · hh:mm")
                        font.pixelSize: 12
                        opacity: 0.8
                    }
                    Label {
                        Layout.fillWidth: true
                        text: row.modelData.title
                        textFormat: Text.PlainText
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                }
                ToolButton {
                    objectName: "setupCalendarRecording"
                    visible: upcoming.linked
                    text: qsTr("Set up recording")
                    enabled: meetings.state === "idle"
                    onClicked: upcoming.setupRecording(row.modelData.title)
                }
            }
        }
    }
}
