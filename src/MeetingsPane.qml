import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: pane
    required property var shell
    property bool dictation: false
    property string selectedId: ""
    readonly property bool upcoming: meetingTabs.currentIndex === 2
    readonly property var listedMeetings: {
        if (upcoming)
            return []
        const source = meetingTabs.currentIndex === 1 ? meetings.entries
            : meetings.entries.filter(entry => entry.state === "transcribed" && !entry.dictation)
        const query = meetingSearch.text.trim().toLowerCase()
        return query ? source.filter(entry => meetings.transcriptMatches.includes(entry.id) ||
            [entry.title, entry.summary, ...(entry.keyPoints || [])].some(value =>
                String(value || "").toLowerCase().includes(query))) : source
    }
    readonly property var record: listedMeetings.find(entry => entry.id === selectedId)
    readonly property bool macOS: Qt.platform.os === "osx"
    readonly property bool idle: meetings.state === "idle"
    readonly property string transcriptText: record?.state === "transcribed" ? meetings.transcript(record.id) : ""

    spacing: 9

    onVisibleChanged: {
        if (!visible && upcoming)
            meetingTabs.currentIndex = 0
        meetings.searchTranscripts(visible ? meetingSearch.text : "")
    }

    function selectPassage(id, phrase) {
        if (!phrase || record?.id !== id)
            return
        const start = transcriptText.toLowerCase().indexOf(phrase.toLowerCase())
        if (start < 0)
            return
        detailMode.currentIndex = 0
        Qt.callLater(() => {
            if (pane.record?.id !== id || detailMode.currentIndex !== 0)
                return
            detail.select(start, start + phrase.length)
            const y = detail.positionToRectangle(start).y
            const viewport = detailScroll.contentItem
            viewport.contentY = Math.max(0, Math.min(y - viewport.height / 3, viewport.contentHeight - viewport.height))
        })
    }

    function showEntry(id, phrase = "") {
        const entry = meetings.entries.find(item => item.id === id)
        if (!entry)
            return
        meetingTabs.currentIndex = entry.state === "transcribed" && !entry.dictation ? 0 : 1
        meetingSearch.clear()
        selectedId = id
        detailMode.currentIndex = record?.summary ? 1 : 0
        meetingList.positionViewAtIndex(listedMeetings.findIndex(item => item.id === id), ListView.Contain)
        selectPassage(id, phrase)
    }

    function showCalendar() {
        meetingTabs.currentIndex = 2
    }

    function revealEvent(id) {
        calendarAgenda.reveal(id)
    }

    function openSpeechSettings() {
        modelDialog.open()
    }

    function openRecorder(voiceOnly, title = "") {
        dictation = Boolean(voiceOnly)
        titleField.text = title
        meetings.refreshDevices()
        recordDialog.open()
    }

    function meetingState(value) {
        switch (value) {
        case "transcribed": return qsTr("Transcript ready")
        case "interrupted": return qsTr("Recording interrupted")
        case "capturing": return qsTr("Recording")
        default: return qsTr("Audio saved")
        }
    }

    Flow {
        Layout.fillWidth: true
        visible: !pane.upcoming
        spacing: 5
        Label {
            text: qsTr("Meetings")
            font.pixelSize: 19
            font.weight: Font.DemiBold
            height: recordButton.implicitHeight
            verticalAlignment: Text.AlignVCenter
        }
        Button {
            text: qsTr("Record")
            id: recordButton
            objectName: "recordMeeting"
            visible: !shell.privateWindow
            enabled: pane.idle
            onClicked: pane.openRecorder()
        }
        Button {
            text: qsTr("Import audio")
            visible: !shell.privateWindow
            enabled: pane.idle
            onClicked: importDialog.open()
        }
        ToolButton {
            text: qsTr("Speech settings")
            visible: !shell.privateWindow
            enabled: pane.idle
            onClicked: modelDialog.open()
        }
    }

    Label {
        Layout.fillWidth: true
        visible: Boolean(text)
        text: shell.privateWindow ? qsTr("Use a regular browser profile to keep meeting recordings.")
            : meetings.notice
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    Flow {
        spacing: 4
        visible: meetings.captureActive || ["importing", "transcribing", "summarizing"].includes(meetings.state)
        Layout.fillWidth: true
        Label {
            visible: meetings.captureActive
            text: qsTr("%1:%2").arg(Math.floor(meetings.elapsed / 60)).arg(("0" + meetings.elapsed % 60).slice(-2))
            font.bold: true
        }
        Button { visible: meetings.state === "recording"; text: qsTr("Pause recording"); onClicked: meetings.pause() }
        Button { visible: meetings.state === "paused"; text: qsTr("Resume recording"); onClicked: meetings.resume() }
        Button {
            visible: ["starting", "recording", "paused"].includes(meetings.state)
            text: qsTr("Stop and save")
            onClicked: meetings.finishRecording()
        }
        ToolButton {
            visible: ["starting", "recording", "paused"].includes(meetings.state)
            text: qsTr("Discard")
            onClicked: discardDialog.open()
        }
        Button {
            visible: !meetings.captureActive
            text: qsTr("Cancel work")
            onClicked: meetings.cancelWork()
        }
    }

    TabBar {
        id: meetingTabs
        objectName: "meetingTabs"
        visible: !shell.privateWindow
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        onCurrentIndexChanged: if (pane.upcoming) meetingSearch.clear()
        TabButton { text: qsTr("Meetings") }
        TabButton { text: qsTr("Recordings") }
        TabButton { objectName: "upcomingTab"; text: qsTr("Upcoming") }
    }

    UpcomingMeetings {
        id: calendarAgenda
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 0
        visible: pane.upcoming && !shell.privateWindow
        shell: pane.shell
        onSetupRecording: title => pane.openRecorder(false, title)
    }

    TextField {
        id: meetingSearch
        objectName: "meetingSearch"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: !shell.privateWindow && !pane.upcoming && meetings.entries.length > 0
        placeholderText: qsTr("Search meetings, notes and transcripts")
        onTextChanged: if (pane.visible) meetings.searchTranscripts(text)
        selectByMouse: true
        Keys.onEscapePressed: clear()
    }

    ListView {
        id: meetingList
        visible: !pane.upcoming
        objectName: "meetingList"
        Layout.fillWidth: true
        Layout.fillHeight: !pane.record
        Layout.preferredHeight: pane.record ? 119 : 220
        clip: true
        model: pane.listedMeetings
        delegate: ItemDelegate {
            required property var modelData
            objectName: "meetingResult-" + modelData.id
            width: meetingList.width
            highlighted: modelData.id === pane.selectedId
            text: qsTr("%1 · %2").arg(modelData.title).arg(pane.meetingState(modelData.state))
            onClicked: {
                pane.selectedId = modelData.id
                detailMode.currentIndex = 0
                pane.selectPassage(modelData.id, meetingSearch.text.trim())
            }
        }
        Label {
            anchors.centerIn: parent
            visible: meetingList.count === 0 && !shell.privateWindow
            width: parent.width
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: !meetingSearch.text && meetingTabs.currentIndex === 0
                ? qsTr("Transcribed meetings appear here. Open Recordings to play or transcribe saved audio.")
                : meetings.searchingTranscripts ? qsTr("Searching transcripts…")
                : meetings.entries.length ? qsTr("No matching meetings.") : qsTr("Record a meeting or import existing audio.")
        }
    }

    Connections {
        target: meetings
        function onChanged() {
            if (meetings.captureActive || meetings.state === "importing")
                meetingTabs.currentIndex = 1
            if (meetings.captureActive || meetings.state === "importing" || !meetings.entries.length)
                meetingSearch.clear()
            if (meetings.activeId && (!pane.selectedId || meetings.captureActive || meetings.state === "importing"))
                pane.selectedId = meetings.activeId
        }
    }

    Flow {
        spacing: 4
        visible: Boolean(pane.record)
        Layout.fillWidth: true
        Button {
            visible: pane.record?.state === "interrupted"
            text: qsTr("Recover audio")
            enabled: pane.idle
            onClicked: meetings.recover(pane.selectedId)
        }
        Button {
            visible: ["saved", "transcribed"].includes(pane.record?.state)
            text: qsTr("Play")
            onClicked: meetings.play(pane.selectedId)
        }
        Button {
            visible: ["saved", "transcribed"].includes(pane.record?.state)
            text: qsTr("Transcribe")
            enabled: pane.idle
            onClicked: transcribeDialog.open()
        }
        Button {
            visible: Boolean(pane.transcriptText)
            text: qsTr("Make notes")
            enabled: pane.idle
            onClicked: if (shell.requireProvider()) meetings.summarize(pane.selectedId)
        }
        Button {
            visible: Boolean(pane.transcriptText)
            text: qsTr("Attach transcript")
            onClicked: shell.useMeetingTranscript(pane.selectedId, pane.record.title, pane.transcriptText)
        }
        ToolButton {
            objectName: "draftTeamInsight"
            visible: !shell.privateWindow && pane.record?.state === "transcribed"
                && ((pane.record?.keyPoints && pane.record.keyPoints.length > 0) || Boolean(pane.record?.summary))
            text: qsTr("Draft team insight…")
            onClicked: {
                const points = pane.record?.keyPoints || []
                let proposed = points.length > 0 ? String(points[0] || "") : ""
                if (!proposed && pane.record?.summary) {
                    const lines = String(pane.record.summary).split(/\r?\n/).map(line => line.trim()).filter(Boolean)
                    proposed = lines.length > 0 ? lines[0] : ""
                }
                const parsedMs = pane.record?.date ? Date.parse(pane.record.date) : NaN
                const ts = !isNaN(parsedMs) ? Math.floor(parsedMs / 1000) : Math.floor(Date.now() / 1000)
                if (typeof teamMemory !== "undefined" && teamMemory) {
                    teamMemory.prepareMeetingDraft(
                        pane.selectedId,
                        pane.record?.title || "",
                        ts,
                        proposed,
                        "project_update",
                        "",
                        "",
                        0.9,
                        false
                    )
                }
                shell.navigate("waypoint://team-memory")
            }
        }
        ToolButton {
            text: "⋯"
            Accessible.name: qsTr("Meeting options")
            enabled: pane.idle
            onClicked: meetingOptions.open()
            Menu {
                id: meetingOptions
                MenuItem { text: qsTr("Delete meeting"); onTriggered: deleteDialog.open() }
            }
        }
    }
    TabBar {
        id: detailMode
        visible: Boolean(pane.transcriptText)
        Layout.fillWidth: true
        TabButton { text: qsTr("Transcript") }
        TabButton { text: qsTr("Notes"); enabled: Boolean(pane.record?.summary) }
    }
    ScrollView {
        id: detailScroll
        visible: Boolean(pane.record)
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        TextArea {
            id: detail
            objectName: "meetingDetailText"
            readOnly: true
            selectByMouse: true
            persistentSelection: true
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            text: detailMode.currentIndex === 1 && pane.record?.summary ? pane.record.summary : pane.transcriptText
        }
    }

    Item {
        visible: false
        Layout.preferredHeight: 0

        Dialog {
            id: discardDialog
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(440, shell.width - 30)
            modal: true
            title: qsTr("Discard recording")
            standardButtons: Dialog.Yes | Dialog.No
            Label {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Stop recording and discard the audio captured so far?")
            }
            onAccepted: meetings.discardRecording()
        }

        Dialog {
            id: deleteDialog
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(440, shell.width - 30)
            modal: true
            title: qsTr("Delete meeting")
            standardButtons: Dialog.Yes | Dialog.No
            Label {
                width: parent.width
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: qsTr("Delete “%1” and its local audio, transcript and notes?").arg(pane.record?.title || "")
            }
            onAccepted: {
                meetings.remove(pane.selectedId)
                if (!meetings.entries.some(entry => entry.id === pane.selectedId))
                    pane.selectedId = ""
            }
        }

        Dialog {
            id: recordDialog
            background: Rectangle { radius: 24; color: pane.shell.surface }
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(440, shell.width - 30)
            modal: true
            title: pane.dictation ? qsTr("Dictate to companion") : qsTr("Record meeting")
            standardButtons: Dialog.Cancel
            ColumnLayout {
                width: parent.width
                TextField {
                    id: titleField
                    objectName: "recordingTitle"
                    visible: !pane.dictation
                    Layout.fillWidth: true
                    placeholderText: qsTr("Meeting title")
                    maximumLength: 160
                }
                Label { visible: !pane.macOS; text: qsTr("Microphone") }
                ComboBox {
                    id: mic
                    visible: !pane.macOS
                    Layout.fillWidth: true
                    model: [{ name: "", description: qsTr("No microphone") }].concat(meetings.devices.filter(device => !device.monitor))
                    textRole: "description"
                    valueRole: "name"
                }
                Label { visible: !pane.dictation && !pane.macOS; text: qsTr("Desktop audio output") }
                ComboBox {
                    id: monitor
                    visible: !pane.dictation && !pane.macOS
                    Layout.fillWidth: true
                    model: [{ name: "", description: qsTr("No desktop audio") }].concat(meetings.devices.filter(device => device.monitor))
                    textRole: "description"
                    valueRole: "name"
                }
                Label {
                    visible: pane.macOS
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: pane.dictation ? qsTr("Uses the default microphone in macOS Sound settings.")
                        : qsTr("Uses the default microphone in macOS Sound settings. System audio capture is unavailable.")
                }
                Label {
                    visible: !pane.macOS || pane.dictation
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: pane.dictation ? qsTr("After you stop, the local transcript goes into the companion draft.")
                        : qsTr("The selected desktop output can include audio from other apps. Recording starts when you choose Start recording.")
                }
                Label {
                    visible: !pane.dictation && meetings.autoTranscribe && Boolean(meetings.modelPath)
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Saving starts local transcription. You can turn this off in Speech settings.")
                }
                Button {
                    text: qsTr("Start recording")
                    enabled: (pane.macOS || Boolean(mic.currentValue || (!pane.dictation && monitor.currentValue))) && pane.idle
                    onClicked: {
                        if (pane.dictation)
                            meetings.startDictation(pane.macOS ? "default" : mic.currentValue)
                        else
                            meetings.start(titleField.text, pane.macOS ? "default" : mic.currentValue,
                                           pane.macOS ? "" : monitor.currentValue)
                        recordDialog.close()
                    }
                }
            }
        }

        Dialog {
            id: importDialog
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(440, shell.width - 30)
            modal: true
            title: qsTr("Import audio")
            standardButtons: Dialog.Cancel
            ColumnLayout {
                width: parent.width
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Drop a local audio file here or enter its path.")
                    wrapMode: Text.Wrap
                }
                DropArea {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 65
                    Rectangle {
                        anchors.fill: parent
                        color: parent.containsDrag ? shell.edge : shell.surface
                        border.color: shell.edge
                        Label { anchors.centerIn: parent; text: qsTr("Drop audio here") }
                    }
                    onDropped: function(drop) {
                        if (drop.hasUrls) {
                            meetings.importAudio(drop.urls[0], "")
                            importDialog.close()
                            drop.acceptProposedAction()
                        }
                    }
                }
                TextField {
                    id: audioPath
                    Layout.fillWidth: true
                    placeholderText: qsTr("Local audio file path")
                    selectByMouse: true
                }
                Button {
                    text: qsTr("Import")
                    enabled: Boolean(audioPath.text.trim())
                    onClicked: { meetings.importPath(audioPath.text, ""); importDialog.close() }
                }
            }
        }

        Dialog {
            id: modelDialog
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(440, shell.width - 30)
            modal: true
            title: qsTr("Speech settings")
            standardButtons: Dialog.Save | Dialog.Cancel
            onOpened: {
                modelField.text = meetings.modelPath
                automatic.checked = meetings.autoTranscribe
            }
            onAccepted: {
                meetings.modelPath = modelField.text
                meetings.autoTranscribe = automatic.checked
            }
            ColumnLayout {
                width: parent.width
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Select a local whisper.cpp model for offline transcription.")
                }
                TextField {
                    id: modelField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Model file path")
                    selectByMouse: true
                }
                CheckBox {
                    id: automatic
                    objectName: "autoTranscribeMeetings"
                    text: qsTr("Transcribe new recordings automatically")
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("After saving, Waypoint uses the local model to transcribe audio. It extracts short points and suggested tasks on this device.")
                }
            }
        }

        Dialog {
            id: transcribeDialog
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(440, shell.width - 30)
            modal: true
            title: qsTr("Transcribe audio")
            standardButtons: Dialog.Cancel
            ColumnLayout {
                width: parent.width
                Label { text: qsTr("Spoken language") }
                ComboBox {
                    id: language
                    Layout.fillWidth: true
                    model: [{ label: qsTr("Detect automatically"), key: "auto" }, { label: qsTr("Finnish"), key: "fi" },
                        { label: qsTr("English"), key: "en" }, { label: qsTr("Swedish"), key: "sv" }]
                    textRole: "label"
                    valueRole: "key"
                }
                TextField {
                    id: preferred
                    Layout.fillWidth: true
                    placeholderText: qsTr("Names or preferred terms")
                    maximumLength: 400
                }
                Button {
                    text: qsTr("Start transcription")
                    onClicked: { meetings.transcribe(pane.selectedId, language.currentValue, preferred.text); transcribeDialog.close() }
                }
            }
        }
    }
}
