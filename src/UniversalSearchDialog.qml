import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "universalSearchDialog"
    parent: Overlay.overlay
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.max(24, Math.round(parent.height * 0.12)) : 24
    width: Math.min(620, Math.max(320, (parent ? parent.width : 680) - 32))
    modal: true
    focus: true
    padding: 16
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property var shell: null
    property var tabsModel: null
    property var chatHistoryModel: typeof chatHistory !== "undefined" ? chatHistory : null
    property var workspaceModel: typeof workspace !== "undefined" ? workspace : null
    property var settingsModel: typeof browserSettings !== "undefined" ? browserSettings : null
    property var meetingModel: typeof meetings !== "undefined" ? meetings : null
    property var calendarModel: typeof meetingCalendar !== "undefined" ? meetingCalendar : null
    property var routineModel: typeof routineScheduler !== "undefined" ? routineScheduler : null
    property bool privateWindow: false
    property var results: []

    readonly property color bgColor: typeof theme !== "undefined" && theme ? theme.background : palette.window
    readonly property color fgColor: typeof theme !== "undefined" && theme ? theme.foreground : palette.windowText
    readonly property color accentColor: typeof theme !== "undefined" && theme ? theme.accent : palette.highlight
    readonly property color surfaceColor: typeof theme !== "undefined" && theme && theme.colors && theme.colors.lighter_background
        ? theme.colors.lighter_background
        : Qt.tint(bgColor, Qt.alpha(fgColor, 0.045))
    readonly property color edgeColor: Qt.alpha(fgColor, 0.16)

    readonly property var fallbackRoutes: [
        { id: "settings", title: qsTr("Settings"), section: qsTr("Settings"), route: "waypoint://settings", keywords: "general search engine shortcuts homepage", privateAllowed: true },
        { id: "privacy", title: qsTr("Privacy"), section: qsTr("Settings"), route: "waypoint://settings/privacy", keywords: "content blocker trackers cookies cache clear data", privateAllowed: true },
        { id: "downloads", title: qsTr("Downloads"), section: qsTr("Settings"), route: "waypoint://settings/downloads", keywords: "folder save files", privateAllowed: true },
        { id: "permissions", title: qsTr("Site permissions"), section: qsTr("Settings"), route: "waypoint://settings/site-permissions", keywords: "camera microphone location notifications", privateAllowed: false },
        { id: "usage", title: qsTr("Token usage"), section: qsTr("Settings"), route: "waypoint://settings/usage", keywords: "tokens usage codex claude gemini antigravity agy", privateAllowed: false },
        { id: "skills", title: qsTr("Skills"), section: qsTr("Skills"), route: "waypoint://skills", keywords: "workflows templates", privateAllowed: false },
        { id: "memory", title: qsTr("Memory"), section: qsTr("Memory"), route: "waypoint://settings/memory", keywords: "notes facts preferences", privateAllowed: false },
        { id: "chats", title: qsTr("Chats"), section: qsTr("Chats"), route: "waypoint://chats", keywords: "conversations history", privateAllowed: false },
        { id: "projects", title: qsTr("Projects"), section: qsTr("Workspace"), route: "waypoint://projects", keywords: "projects collections links notes", privateAllowed: true },
        { id: "mcp", title: qsTr("MCP integrations"), section: qsTr("Settings"), route: "waypoint://settings/mcp", keywords: "mcp servers tools jsonrpc api", privateAllowed: true },
        { id: "extensions", title: qsTr("Extensions"), section: qsTr("Settings"), route: "waypoint://settings/extensions", keywords: "extensions addons unpacked manifest", privateAllowed: false }
    ]

    signal activateResult(string kind, var payload)

    background: Rectangle {
        radius: 12
        color: dialog.surfaceColor
        border.color: dialog.edgeColor
        border.width: 1
    }

    function openSearch(initialQuery = "") {
        queryField.text = initialQuery || ""
        refreshResults()
        open()
    }

    function isPrivateAllowedRoute(route) {
        if (!privateWindow)
            return true
        const blocked = [
            "waypoint://chats",
            "waypoint://memory",
            "waypoint://settings/memory",
            "waypoint://settings/import",
            "waypoint://skills",
            "waypoint://settings/usage",
            "waypoint://settings/site-permissions"
        ]
        return !blocked.includes(String(route || ""))
    }

    function matchScore(tokens, primary, secondary) {
        const p = String(primary || "").toLowerCase()
        const s = String(secondary || "").toLowerCase()
        if (tokens.length === 0)
            return 10
        const combined = p + " " + s
        for (let i = 0; i < tokens.length; i++) {
            if (!combined.includes(tokens[i]))
                return 0
        }
        const full = tokens.join(" ")
        if (p === full)
            return 120
        if (p.startsWith(full))
            return 95
        let score = 0
        for (let i = 0; i < tokens.length; i++) {
            const token = tokens[i]
            if (p.startsWith(token))
                score += 45
            else if (p.includes(" " + token) || p.includes("/" + token) || p.includes("-" + token))
                score += 35
            else if (p.includes(token))
                score += 28
            else if (s.includes(token))
                score += 14
        }
        return score
    }

    function workspaceMatches(tokens, items, limit) {
        if (privateWindow || !tokens.length)
            return
        // Search metadata only. Large transcripts are scanned in the Meetings pane.
        const matches = []
        function add(kind, id, badge, title, detail, extra = "") {
            if (!id || !title)
                return
            const score = matchScore(tokens, title, [badge, detail, extra].join(" "))
            if (score > 0)
                matches.push({kind, badge, title, subtitle: detail, score: score + 16,
                              priority: 4, payload: {id}})
        }
        const entries = meetingModel?.entries || []
        const titles = new Map()
        for (const meeting of entries) {
            if (meeting.dictation)
                continue
            titles.set(meeting.id, meeting.title)
            const notes = (meeting.keyPoints || []).join(" ")
            add("meeting", meeting.id, meeting.state === "transcribed" ? qsTr("Meeting") : qsTr("Recording"),
                meeting.title, notes || meeting.date || "", meeting.summary || "")
        }
        for (const task of meetingModel?.tasks || [])
            add("task", task.id, qsTr("Task"), task.text,
                [task.done ? qsTr("Completed") : qsTr("Open"), titles.get(task.meetingId)].filter(Boolean).join(" · "))
        for (const row of routineModel?.routines || [])
            add("routine", row.id, row.trigger ? qsTr("Agent") : qsTr("Routine"), row.name,
                row.paused ? qsTr("Paused") : row.pendingId && !row.queued ? qsTr("Needs review") : row.question,
                [row.keyword, row.companion, row.question].join(" "))
        if (calendarModel?.connected) {
            for (const event of calendarModel.events)
                add("event", event.id, qsTr("Upcoming"), event.title,
                    new Date(event.start).toLocaleString(Qt.locale(), Locale.ShortFormat))
        }
        matches.sort((a, b) => b.score - a.score)
        const counts = {}
        for (const match of matches) {
            const count = counts[match.kind] || 0
            if (count < limit) {
                items.push(match)
                counts[match.kind] = count + 1
            }
        }
    }

    function refreshResults() {
        const trimmed = queryField.text.trim()
        const tokens = trimmed ? trimmed.toLowerCase().split(/\s+/).filter(Boolean) : []
        const perCategoryLimit = tokens.length > 0 ? 10 : 6
        const items = []
        workspaceMatches(tokens, items, perCategoryLimit)

        // 1. Open Tabs
        if (tabsModel) {
            const count = typeof tabsModel.count === "number" ? tabsModel.count : (tabsModel.length || 0)
            let added = 0
            for (let i = 0; i < count && added < perCategoryLimit; i++) {
                const row = typeof tabsModel.get === "function" ? tabsModel.get(i) : tabsModel[i]
                if (!row || row.workerOrigin)
                    continue
                const tabId = row.tabId !== undefined ? row.tabId : (row.id !== undefined ? row.id : i)
                if (row.ownerChat && shell && !shell.canUseTab(tabId))
                    continue
                const liveView = shell && typeof shell.tabPage === "function" ? shell.tabPage(tabId) : null
                const url = String(liveView?.url || row.url || row.initialUrl || row.page || "")
                const title = String(liveView?.title || row.heading || row.title || url || qsTr("Tab"))
                const score = matchScore(tokens, title, url)
                if (score <= 0)
                    continue
                items.push({
                    kind: "tab",
                    badge: qsTr("Tab"),
                    title,
                    subtitle: url,
                    score: score + 24,
                    priority: 1,
                    payload: { tabId, index: i, title, url }
                })
                added++
            }
        }

        // 2. Saved Chats (hidden in private mode)
        if (!privateWindow && chatHistoryModel && typeof chatHistoryModel.search === "function") {
            const chatRows = chatHistoryModel.search(trimmed, false) || []
            let added = 0
            for (let i = 0; i < chatRows.length && added < perCategoryLimit; i++) {
                const entry = chatRows[i]
                if (!entry || !entry.id)
                    continue
                const title = String(entry.title || qsTr("Chat"))
                const companion = String(entry.companion || "")
                const score = tokens.length > 0 ? Math.max(matchScore(tokens, title, companion), 22) : 10
                items.push({
                    kind: "chat",
                    badge: qsTr("Chat"),
                    title,
                    subtitle: companion,
                    score: score + (entry.pinned ? 22 : 18),
                    priority: 2,
                    payload: {
                        id: entry.id,
                        title,
                        companion,
                        unread: Boolean(entry.unread),
                        routine: Boolean(entry.routine)
                    }
                })
                added++
            }
        }

        // 3. Bookmarks & 4. History
        const seenUrls = {}
        if (workspaceModel && workspaceModel.bookmarks) {
            const bookmarks = workspaceModel.bookmarks
            let added = 0
            for (let i = 0; i < bookmarks.length && added < perCategoryLimit; i++) {
                const entry = bookmarks[i]
                const url = String(entry?.url || "")
                if (!url)
                    continue
                const title = String(entry?.title || url)
                const score = matchScore(tokens, title, url)
                if (score <= 0)
                    continue
                seenUrls[url] = true
                items.push({
                    kind: "url",
                    badge: qsTr("Bookmark"),
                    title,
                    subtitle: url,
                    score: score + 16,
                    priority: 3,
                    payload: { url, title, source: "bookmark" }
                })
                added++
            }
        }

        if (workspaceModel && workspaceModel.history) {
            const history = workspaceModel.history
            let added = 0
            for (let i = 0; i < history.length && added < perCategoryLimit; i++) {
                const entry = history[i]
                const url = String(entry?.url || "")
                if (!url || seenUrls[url])
                    continue
                const title = String(entry?.title || url)
                const score = matchScore(tokens, title, url)
                if (score <= 0)
                    continue
                seenUrls[url] = true
                items.push({
                    kind: "url",
                    badge: qsTr("History"),
                    title,
                    subtitle: url,
                    score: score + 10,
                    priority: 4,
                    payload: { url, title, source: "history" }
                })
                added++
            }
        }

        // 5. Reports
        if (!privateWindow && workspaceModel && workspaceModel.reports) {
            const reports = workspaceModel.reports
            let added = 0
            for (let i = 0; i < reports.length && added < perCategoryLimit; i++) {
                const entry = reports[i]
                if (!entry)
                    continue
                const title = String(entry.title || qsTr("Report"))
                const body = String(entry.body || "")
                const score = matchScore(tokens, title, body)
                if (score <= 0)
                    continue
                items.push({
                    kind: "report",
                    badge: qsTr("Report"),
                    title,
                    subtitle: String(entry.date || ""),
                    score: score + 12,
                    priority: 5,
                    payload: entry
                })
                added++
            }
        }

        // 5b. Workspace Projects
        if (!privateWindow && typeof libraryProjects !== "undefined" && libraryProjects && libraryProjects.projects) {
            const projList = libraryProjects.projects
            let added = 0
            for (let i = 0; i < projList.length && added < perCategoryLimit; i++) {
                const entry = projList[i]
                if (!entry || !entry.id)
                    continue
                const title = String(entry.name || qsTr("Project"))
                const desc = String(entry.description || "")
                const score = matchScore(tokens, title, desc)
                if (score <= 0)
                    continue
                items.push({
                    kind: "project",
                    badge: qsTr("Project"),
                    title,
                    subtitle: desc || qsTr("%1 items").arg(entry.itemCount || 0),
                    score: score + 16,
                    priority: 5,
                    payload: { id: entry.id, name: title }
                })
                added++
            }
        }

        // 6. Skills (hidden in private mode)
        if (!privateWindow && workspaceModel && workspaceModel.workflows) {
            const skills = workspaceModel.workflows
            let added = 0
            for (let i = 0; i < skills.length && added < perCategoryLimit; i++) {
                const entry = skills[i]
                if (!entry)
                    continue
                const title = String(entry.title || qsTr("Skill"))
                const secondary = [entry.scope || "", entry.goal || ""].join(" ")
                const score = matchScore(tokens, title, secondary)
                if (score <= 0)
                    continue
                items.push({
                    kind: "skill",
                    badge: qsTr("Skill"),
                    title,
                    subtitle: String(entry.scope || qsTr("All companions")),
                    score: score + 14,
                    priority: 6,
                    payload: entry
                })
                added++
            }
        }

        // 7. Settings routes
        let settingsMatches = []
        if (settingsModel && typeof settingsModel.searchSettings === "function") {
            settingsMatches = settingsModel.searchSettings(trimmed) || []
        } else {
            settingsMatches = fallbackRoutes.filter(entry => {
                if (privateWindow && !entry.privateAllowed)
                    return false
                return matchScore(tokens, entry.title, [entry.section, entry.keywords, entry.route].join(" ")) > 0
            })
        }
        let addedRoutes = 0
        for (let i = 0; i < settingsMatches.length && addedRoutes < perCategoryLimit; i++) {
            const entry = settingsMatches[i]
            if (!entry || !entry.route || !isPrivateAllowedRoute(entry.route))
                continue
            const title = String(entry.title || entry.route)
            const section = String(entry.section || "")
            const kw = Array.isArray(entry.keywords) ? entry.keywords.join(" ") : String(entry.keywords || "")
            const score = tokens.length > 0
                ? Math.max(matchScore(tokens, title, [section, kw, entry.route].join(" ")), 20)
                : 10
            items.push({
                kind: "route",
                badge: qsTr("Setting"),
                title,
                subtitle: section ? section + " · " + entry.route : String(entry.route),
                score: score + 15,
                priority: 7,
                payload: {
                    id: String(entry.id || ""),
                    title,
                    section,
                    route: String(entry.route)
                }
            })
            addedRoutes++
        }

        items.sort((a, b) => {
            if (b.score !== a.score)
                return b.score - a.score
            if (a.priority !== b.priority)
                return a.priority - b.priority
            return a.title.localeCompare(b.title)
        })

        results = items.slice(0, 40)
        resultsList.currentIndex = results.length > 0 ? 0 : -1
    }

    function moveSelection(delta) {
        if (resultsList.count <= 0)
            return false
        const base = resultsList.currentIndex < 0 ? 0 : resultsList.currentIndex
        resultsList.currentIndex = Math.max(0, Math.min(resultsList.count - 1, base + delta))
        resultsList.positionViewAtIndex(resultsList.currentIndex, ListView.Contain)
        return true
    }

    function activateIndex(index) {
        if (index < 0 || index >= results.length)
            return false
        const entry = results[index]
        if (!entry)
            return false
        close()
        activateResult(entry.kind, entry.payload)
        return true
    }

    function activateCurrent() {
        return activateIndex(resultsList.currentIndex >= 0 ? resultsList.currentIndex : 0)
    }

    onOpened: {
        refreshResults()
        queryField.selectAll()
        queryField.forceActiveFocus()
    }

    contentItem: ColumnLayout {
        spacing: 10

        TextField {
            id: queryField
            objectName: "universalSearchInput"
            Layout.fillWidth: true
            placeholderText: qsTr("Search tabs, chats, meetings, tasks, routines and more")
            Accessible.name: qsTr("Quick search")
            onTextChanged: dialog.refreshResults()
            Keys.onDownPressed: function(event) {
                dialog.moveSelection(1)
                event.accepted = true
            }
            Keys.onUpPressed: function(event) {
                dialog.moveSelection(-1)
                event.accepted = true
            }
            Keys.onReturnPressed: function(event) {
                dialog.activateCurrent()
                event.accepted = true
            }
            Keys.onEnterPressed: function(event) {
                dialog.activateCurrent()
                event.accepted = true
            }
            Keys.onEscapePressed: function(event) {
                dialog.close()
                event.accepted = true
            }
        }

        ListView {
            id: resultsList
            objectName: "universalSearchList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(360, Math.max(84, count * 48))
            clip: true
            model: dialog.results
            highlightFollowsCurrentItem: true
            delegate: ItemDelegate {
                id: row
                required property int index
                required property var modelData
                objectName: "universalSearchRow"
                width: resultsList.width
                height: 48
                focusPolicy: Qt.NoFocus
                highlighted: ListView.isCurrentItem
                onClicked: dialog.activateIndex(index)
                contentItem: RowLayout {
                    spacing: 10
                    Rectangle {
                        radius: 6
                        color: Qt.alpha(dialog.accentColor, 0.16)
                        border.color: Qt.alpha(dialog.accentColor, 0.35)
                        border.width: 1
                        implicitWidth: Math.max(66, badgeLabel.implicitWidth + 14)
                        implicitHeight: badgeLabel.implicitHeight + 6
                        Label {
                            id: badgeLabel
                            anchors.centerIn: parent
                            text: row.modelData.badge
                            textFormat: Text.PlainText
                            font.pixelSize: 11
                            font.bold: true
                            color: dialog.fgColor
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.title
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.bold: row.highlighted
                            color: dialog.fgColor
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: Boolean(row.modelData.subtitle)
                            text: row.modelData.subtitle
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            opacity: 0.72
                            font.pixelSize: 12
                            color: dialog.fgColor
                        }
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: resultsList.count === 0
                text: qsTr("No matching results.")
                textFormat: Text.PlainText
                opacity: 0.72
                color: dialog.fgColor
            }
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Use Up and Down to navigate, Enter to open, Escape to close")
            textFormat: Text.PlainText
            font.pixelSize: 11
            opacity: 0.65
            color: dialog.fgColor
            wrapMode: Text.Wrap
        }
    }
}
