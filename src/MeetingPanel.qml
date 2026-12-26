import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: panel
    required property var recorder
    property bool compact: false
    signal showMeeting(string meetingId)
    signal setupRequested()
    readonly property bool capturing: recorder.captureActive
    readonly property var current: recorder.entries.find(row => row.id === recorder.activeId)
    readonly property var latest: recorder.entries.find(row => row.summary || row.keyPoints?.length) || recorder.entries[0]
    readonly property bool showNotice: recorder.state === "idle" && Boolean(recorder.notice)
    readonly property string clock: Math.floor(recorder.elapsed / 60) + ":" + String(recorder.elapsed % 60).padStart(2, "0")
    readonly property string status: {
        switch (recorder.state) {
        case "starting": return qsTr("Starting…")
        case "paused": return qsTr("Paused")
        case "recording": return qsTr("Recording")
        case "stopping": return qsTr("Stopping…")
        case "saving": return qsTr("Saving…")
        case "transcribing": return qsTr("Transcribing…")
        case "summarizing": return qsTr("Making notes…")
        case "importing": return qsTr("Importing…")
        default: return qsTr("Meetings")
        }
    }
    readonly property color marker: recorder.state === "recording" ? theme.colors.red : theme.accent
    readonly property bool stacked: width < 500 && capturing
    implicitHeight: body.implicitHeight + 20
    radius: 12
    color: Qt.alpha(marker, capturing ? 0.095 : 0.06)
    border.color: Qt.alpha(marker, 0.22)

    GridLayout {
        id: body
        width: parent.width - 24
        anchors.centerIn: parent
        columns: panel.stacked ? 1 : 2
        columnSpacing: 8
        rowSpacing: 0

        AbstractButton {
            id: detailsButton
            objectName: "meetingDetails"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: details.implicitHeight + 4
            Accessible.name: panel.status + " " + caption.text
            onClicked: panel.showMeeting(panel.recorder.state !== "idle" ? panel.recorder.activeId
                : panel.compact ? panel.latest?.id || "" : "")
            contentItem: ColumnLayout {
                id: details
                spacing: 4
                RowLayout {
                    spacing: 7
                    Rectangle { width: 8; height: 8; radius: 4; color: panel.marker }
                    Label {
                        Layout.fillWidth: true
                        text: panel.status
                        elide: Text.ElideRight
                        font.weight: Font.DemiBold
                        color: detailsButton.hovered ? panel.marker : theme.foreground
                    }
                    Label {
                        objectName: "recordingElapsed"
                        visible: panel.capturing
                        text: panel.clock
                        color: theme.foreground
                        font.weight: Font.DemiBold
                    }
                }
                Label {
                    id: caption
                    Layout.fillWidth: true
                    text: panel.showNotice ? panel.recorder.notice
                        : panel.recorder.state !== "idle" ? panel.current?.title || panel.recorder.notice
                        : panel.compact && panel.latest ? panel.latest.title : qsTr("Open recordings and notes")
                    textFormat: Text.PlainText
                    color: Qt.alpha(theme.foreground, 0.78)
                    elide: Text.ElideRight
                    wrapMode: panel.showNotice ? Text.Wrap : Text.NoWrap
                    maximumLineCount: panel.showNotice ? 3 : 1
                    font.pixelSize: 13
                }
            }
        }
        RowLayout {
            spacing: 4
            Layout.alignment: Qt.AlignRight
            Button {
                objectName: "dashboardRecord"
                visible: panel.recorder.state === "idle"
                text: qsTr("Record")
                onClicked: panel.setupRequested()
            }
            Button {
                visible: panel.recorder.state === "transcribing"
                text: qsTr("Cancel work")
                onClicked: panel.recorder.cancelWork()
            }
            Button {
                objectName: "dashboardPause"
                visible: ["recording", "paused"].includes(panel.recorder.state)
                text: panel.recorder.state === "paused" ? qsTr("Resume") : qsTr("Pause")
                onClicked: panel.recorder.state === "paused" ? panel.recorder.resume() : panel.recorder.pause()
            }
            Button {
                objectName: "dashboardSave"
                visible: ["recording", "paused"].includes(panel.recorder.state)
                text: qsTr("Stop and save")
                onClicked: panel.recorder.finishRecording()
            }
        }
    }
}
