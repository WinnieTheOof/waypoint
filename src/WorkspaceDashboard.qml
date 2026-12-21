import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: dashboard
    objectName: "workspaceDashboard"
    required property var shell
    required property var recorder
    required property var agent
    property bool webMode: shell.setupDeferred
    readonly property bool compose: !shell.companionVisible && !shell.splitVisible && !agent.running
    readonly property bool drafting: compose && !webMode
    required property var store
    readonly property var recentMeetings: recorder.entries.filter(row => row.state !== "capturing").slice(0, 3)
    readonly property var reports: store.reports.filter(row => !row.meetingId).slice(0, 3)
    readonly property var recentPages: store.history.slice(0, 4)
    readonly property var activity: {
        if (shell.privateWindow)
            return []
        const rows = agent.delegations.rows.slice()
        if (agent.running && agent.phase !== "delegated")
            rows.unshift({title: agent.goal, phase: agent.phase, foreground: true,
                         needsInput: agent.phase === "waiting_user"})
        for (const routine of routineScheduler.routines) {
            if (routine.state === "running" || routine.queued)
                rows.push({title: routine.name, queued: routine.queued, activeRoutine: routine.id})
        }
        return rows
    }

    function activityDetail(entry) {
        if (entry.needsInput)
            return qsTr("Needs input")
        if (entry.phase === "approval" || entry.phase === "revising")
            return qsTr("Needs review")
        if (entry.queued)
            return qsTr("Queued")
        if (entry.foreground || entry.activeRoutine || entry.runKey)
            return qsTr("Running")
        const state = {finished: qsTr("Finished"), blocked: qsTr("Blocked"), failed: qsTr("Failed"),
                       stopped: qsTr("Stopped"), interrupted: qsTr("Interrupted")}
        return [state[entry.state] || entry.state, entry.provider,
                entry.date ? new Date(entry.date).toLocaleString(Qt.locale(), Locale.ShortFormat) : ""]
            .filter(Boolean).join(" · ")
    }
    readonly property color secondaryText: Qt.alpha(theme.foreground, 0.68)
    property var recentChats: []
    function refreshChats() {
        recentChats = chatHistory.search("", false).slice(0, 4)
    }
    Component.onCompleted: refreshChats()
    Connections {
        target: chatHistory
        function onChanged() { dashboard.refreshChats() }
    }
    property date today: new Date()
    Timer {
        interval: 60000
        running: dashboard.visible
        repeat: true
        onTriggered: dashboard.today = new Date()
    }
    readonly property int gutter: width < 460 ? 14 : 32
    contentWidth: availableWidth
    contentHeight: body.implicitHeight + gutter * 2
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    clip: true

    function meetingDetail(entry) {
        if (entry.summary)
            return entry.summary.replace(/\s+/g, " ").trim()
        if (entry.keyPoints?.length)
            return entry.keyPoints[0]
        if (entry.state === "transcribed")
            return qsTr("Transcript ready")
        if (entry.state === "interrupted")
            return qsTr("Recording interrupted")
        return qsTr("Audio saved")
    }

    component Section: Rectangle {
        id: card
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
        color: dashboard.shell.surface
        border.color: dashboard.shell.edge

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
                    visible: card.kind === "activity" && dashboard.store.runs.length > 0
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
                color: dashboard.secondaryText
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
                            text: card.kind === "meetings" ? dashboard.meetingDetail(modelData)
                                : card.kind === "activity" ? dashboard.activityDetail(modelData)
                                : card.kind === "chats" ? [modelData.pinned ? qsTr("Pinned") : "",
                                    modelData.unread ? qsTr("Unread") : "", modelData.companion
                                    || new Date(modelData.updated).toLocaleDateString()].filter(Boolean).join(" · ")
                                : card.kind === "history" ? modelData.url : (modelData.body || "").replace(/\s+/g, " ").trim()
                            elide: Text.ElideRight
                            maximumLineCount: 1
                            color: dashboard.secondaryText
                            font.pixelSize: 13
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        id: body
        width: Math.min(900, Math.max(0, dashboard.availableWidth - 2 * dashboard.gutter))
        x: (dashboard.availableWidth - width) / 2
        y: dashboard.gutter
        spacing: 16
        RowLayout {
            Layout.fillWidth: true
            Label {
                text: qsTr("Workspace")
                font.pixelSize: body.width < 400 ? 25 : 32
                font.weight: Font.DemiBold
                color: theme.foreground
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Label {
                visible: body.width > 510
                color: dashboard.secondaryText
                text: Qt.formatDate(dashboard.today, "dddd, d MMMM")
            }
            Button {
                objectName: "reviewWorkspaceContext"
                text: qsTr("Context")
                Accessible.name: qsTr("Review workspace context")
                onClicked: dashboard.shell.reviewWorkspaceContext()
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: composer.implicitHeight + 20
            radius: 18
            color: dashboard.shell.surface
            border.color: chatDraft.activeFocus || webSearch.activeFocus ? theme.accent : dashboard.shell.edge
            ColumnLayout {
                id: composer
                anchors.fill: parent
                anchors.margins: 10
                spacing: 3
                TextField {
                    id: webSearch
                    objectName: "dashboardSearch"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !dashboard.drafting
                    background: null
                    placeholderText: qsTr("Search the web")
                    onAccepted: if (text.trim()) dashboard.shell.navigate(text)
                }
                TextField {
                    id: chatDraft
                    objectName: "dashboardDraft"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: dashboard.drafting
                    background: null
                    font.pixelSize: 17
                    placeholderText: qsTr("Work with %1…").arg(dashboard.store.selectedCompanion || qsTr("Companion"))
                    text: dashboard.agent.draftText
                    maximumLength: 4000
                    onTextEdited: dashboard.agent.draftText = text
                    onAccepted: dashboard.shell.reviewDraft()
                }
                RowLayout {
                    visible: dashboard.compose
                    Layout.fillWidth: true
                    ToolButton {
                        objectName: "dashboardChatMode"
                        text: qsTr("Chat")
                        highlighted: dashboard.drafting
                        onClicked: {
                            dashboard.webMode = false
                            chatDraft.forceActiveFocus()
                        }
                    }
                    ToolButton {
                        objectName: "dashboardWebMode"
                        text: qsTr("Web")
                        highlighted: dashboard.webMode
                        onClicked: {
                            dashboard.webMode = true
                            webSearch.forceActiveFocus()
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        id: composerAction
                        objectName: "reviewDashboardDraft"
                        // The Material elevation effect may disappear on the software renderer.
                        background: Rectangle {
                            implicitWidth: 96
                            implicitHeight: 40
                            radius: height / 2
                            color: composerAction.enabled ? theme.accent : dashboard.shell.edge
                            border.color: theme.accentForeground
                            border.width: composerAction.visualFocus || composerAction.down ? 2
                                : composerAction.hovered && composerAction.enabled ? 1 : 0
                        }
                        contentItem: Label {
                            text: composerAction.text
                            color: composerAction.enabled ? theme.accentForeground : dashboard.secondaryText
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.weight: Font.DemiBold
                        }
                        text: dashboard.drafting ? qsTr("Open chat") : qsTr("Search")
                        enabled: dashboard.drafting || Boolean(webSearch.text.trim())
                        onClicked: dashboard.drafting ? dashboard.shell.reviewDraft() : dashboard.shell.navigate(webSearch.text)
                    }
                }
            }
        }
        Flow {
            visible: !dashboard.shell.sidebarDocked && body.width >= 300
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 4
            ToolButton { text: qsTr("Chats"); onClicked: dashboard.shell.openChats() }
            ToolButton { text: qsTr("Routines"); onClicked: dashboard.shell.openDashboardLibrary("routines") }
            ToolButton { text: qsTr("Skills"); onClicked: dashboard.shell.openSkills() }
            ToolButton { text: qsTr("Meetings"); onClicked: dashboard.shell.openMeetings() }
        }
        RowLayout {
            visible: !dashboard.shell.privateWindow && routineScheduler.pendingCount > 0
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                font.weight: Font.DemiBold
                text: qsTr("Agent suggestions (%1)").arg(routineScheduler.pendingCount)
            }
            Button {
                objectName: "reviewAgentMatches"
                text: qsTr("Review")
                onClicked: dashboard.shell.reviewAgentMatches()
            }
        }
        CalendarReminder {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            shell: dashboard.shell
        }
        MeetingPanel {
            Layout.fillWidth: true
            recorder: dashboard.recorder
            onShowMeeting: id => dashboard.shell.openDashboardMeeting(id)
            onSetupRequested: dashboard.shell.setupRecording()
        }
        FollowUpPanel {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            shell: dashboard.shell
            recorder: dashboard.recorder
        }
        Section {
            heading: qsTr("Activity")
            kind: "activity"
            visible: dashboard.activity.length > 0 || dashboard.store.runs.length > 0
            rows: dashboard.activity.concat(showHistory ? dashboard.store.runs.slice(0, 3) : [])
            emptyText: qsTr("No active runs.")
            onBrowse: dashboard.shell.openTaskHistory()
            onSelected: entry => {
                if (entry.foreground)
                    dashboard.shell.companionVisible = true
                else if (entry.activeRoutine)
                    dashboard.shell.revealRoutine(entry.activeRoutine)
                else
                    dashboard.shell.openDashboardLibrary("runs", entry)
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: body.width < 610 ? 1 : 2
            columnSpacing: 14
            rowSpacing: 14
            Section {
                heading: qsTr("Meeting notes")
                kind: "meetings"
                rows: dashboard.recentMeetings
                emptyText: qsTr("Record or import a meeting to see its notes here.")
                onBrowse: dashboard.shell.openMeetings()
                onSelected: entry => dashboard.shell.openDashboardMeeting(entry.id)
            }
            Section {
                heading: qsTr("Saved reports")
                kind: "reports"
                rows: dashboard.reports
                emptyText: qsTr("Save a comparison or research reply from chat to revisit it here.")
                onBrowse: dashboard.shell.openDashboardLibrary("reports")
                onSelected: entry => dashboard.shell.openDashboardLibrary("reports", entry)
            }
            Section {
                heading: qsTr("Continue chatting")
                kind: "chats"
                rows: dashboard.recentChats
                emptyText: qsTr("Pin a chat to keep it at the top of this list.")
                onBrowse: dashboard.shell.openChats()
                onSelected: entry => dashboard.shell.resumeChat(entry.id)
            }
            Section {
                heading: qsTr("Continue browsing")
                kind: "history"
                rows: dashboard.recentPages
                emptyText: qsTr("Recent pages will appear here as you browse.")
                onBrowse: dashboard.shell.openDashboardLibrary("history")
                onSelected: entry => dashboard.shell.navigate(entry.url)
            }
        }
    }
}
