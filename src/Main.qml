import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtWebEngine

ApplicationWindow {
    id: win
    width: 1280
    height: 800
    minimumWidth: 720
    minimumHeight: 500
    visible: true
    title: "Waypoint"
    color: theme.background
    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool setupDeferred: typeof agentProviders !== "undefined" && agentProviders
        ? agentProviders.setupDeferred : false
    property bool companionVisible: !setupDeferred
    property bool libraryVisible: false
    property bool showSidebar: true
    property var floatingDashboard: null
    function activateBrowser() {
        if (visibility === Window.Minimized)
            showNormal()
        if (!active)
            requestActivate()
    }

    function openExternalLink(address) {
        if (privateWindow || profileName !== "default")
            return
        if (openTab(address, true, null) >= 0)
            activateBrowser()
    }
    function toggleFloatingDashboard() {
        if (privateWindow)
            return
        if (floatingDashboard)
            floatingDashboard.close()
        else
            floatingDashboard = floatingComponent.createObject(win, {shell: win, agent: companion})
    }
    Component {
        id: floatingComponent
        FloatingDashboard {
            onClosing: {
                win.floatingDashboard = null
                destroy()
            }
        }
    }
    readonly property bool canDockSidebar: width >= 1150
    readonly property bool sidebarDocked: canDockSidebar && showSidebar && !privateWindow
    function openWorkspaceSearch() { universalSearch.openSearch() }
    function reviewDraft() {
        companionVisible = true
        libraryVisible = false
        companion.focusDraft()
    }
    onCanDockSidebarChanged: if (canDockSidebar && sideDrawer.opened) sideDrawer.close()
    property bool privateWindow: privateSession
    property bool sessionReady: false
    property int activeIndex: 0
    property int lastRegularTab: -1
    property int splitTabId: -1
    property string chatLayout: "side"
    property int nextTabId: 1
    property int nextGroupId: 1
    property var tabGroups: []
    property int viewEpoch: 0
    property var closedTabs: []
    property string libraryMode: "bookmarks"
    property var privateBrowserPermissions: null
    readonly property var browserPermissions: privateWindow
        ? privateBrowserPermissions || workspace.defaultBrowserPermissions() : workspace.browserPermissions
    property var selectedReport: null
    property var permissionRequest: null
    property int permissionTabId: -1
    property int permissionRevision: -1
    property string browserStatus: ""
    property int lifecycleRevision: 0
    property var pendingJsDialog: null
    readonly property bool browserVisible: chatLayout !== "full" || !companionVisible || libraryVisible
    readonly property bool companionRunning: companion.running
    readonly property var page: viewEpoch > 0 && browserVisible && !libraryVisible ? viewAt(activeIndex) : null
    readonly property int tabCount: tabs.count
    readonly property var tabModel: tabs
    readonly property bool splitVisible: browserVisible && splitTabId >= 0 && splitTabId !== activeTabId
        && tabs.get(tabIndex(splitTabId))?.ownerChat === activeOwner
    readonly property int activeTabId: tabs.count ? (tabs.get(activeIndex)?.tabId ?? -1) : -1
    readonly property string activeOwner: tabs.get(activeIndex)?.ownerChat || ""
    readonly property color surface: theme.colors.lighter_background || Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.045))
    readonly property color edge: Qt.alpha(theme.foreground, 0.16)
    readonly property color profileAccent: !privateWindow && typeof browserSettings !== "undefined" && browserSettings && browserSettings.profileAccentColor
        ? browserSettings.profileAccentColor : theme.accent
    readonly property var knowledgeScopes: [{ name: "", label: qsTr("All companions") }]
        .concat(workspace.companions.map(entry => ({ name: entry.name, label: entry.name })))

    function openMemory(seed = "") {
        if (privateWindow)
            return
        libraryMode = "memory"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("memory")
        libraryVisible = true
        memoryPane.open(seed)
    }

    function openTeamMemory() {
        if (privateWindow)
            return
        libraryMode = "team-memory"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("team-memory")
        libraryVisible = true
    }

    function openSkills(draft = null) {
        if (privateWindow)
            return
        libraryMode = "workflows"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("workflows")
        libraryVisible = true
        skillsPane.reset()
        if (draft)
            skillsPane.edit(draft)
    }

    function openProfileOnboarding(offerFirst = false) {
        if (privateWindow || typeof profileOnboarding === "undefined" || !profileOnboarding)
            return false
        if (!offerFirst && !requireProvider())
            return false
        return offerFirst ? profileOnboardingDialog.openOffer() : profileOnboardingDialog.openInterview()
    }

    function openUsage(chatId = "") {
        if (privateWindow)
            return
        libraryMode = "usage"
        librarySection.currentIndex = librarySection.indexOfValue("usage")
        selectedReport = null
        usagePane.showFor(chatId)
        libraryVisible = true
    }

    function openBrowserPermissions(thisTask = false, previewSafeSteps = false) {
        browserPermissionsDialog.showFor(thisTask, previewSafeSteps)
    }

    function saveBrowserPermissions(permissions) {
        if (!privateWindow)
            return workspace.saveBrowserPermissions(permissions)
        privateBrowserPermissions = permissions
        return true
    }

    function useSkill(entry) {
        if (!privateWindow && companion.loadWorkflow(entry)) {
            companionVisible = true
            libraryVisible = false
        }
    }

    function openMeetings() {
        libraryMode = "meetings"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("meetings")
        libraryVisible = true
    }

    function openDashboardMeeting(id) {
        if (privateWindow)
            return
        openMeetings()
        if (id)
            meetingsPane.showEntry(id)
    }

    function showCalendar() {
        if (privateWindow)
            return
        openMeetings()
        meetingsPane.showCalendar()
    }

    function prepareCalendarAgent() {
        if (privateWindow)
            return
        openDashboardLibrary("routines")
        routinesPane.openDraft("", "", 0, "calendar")
    }

    function openAgentSource(id, phrase) {
        if (privateWindow || !id)
            return
        openMeetings()
        meetingsPane.showEntry(id, phrase)
    }

    function openSpeechSettings() {
        if (!privateWindow && meetings.state === "idle")
            meetingsPane.openSpeechSettings()
    }

    function setupRecording() {
        if (privateWindow || meetings.state !== "idle")
            return
        meetingsPane.openRecorder()
    }

    function reviewAgentMatches() {
        if (privateWindow)
            return
        openDashboardLibrary("routines")
        routinesPane.showPending()
    }

    function revealRoutine(id) {
        if (!privateWindow) {
            openDashboardLibrary("routines")
            routinesPane.showList(false, id)
        }
    }

    function openDashboardLibrary(section, entry = null) {
        if (privateWindow)
            return
        libraryMode = section
        librarySection.currentIndex = librarySection.indexOfValue(section)
        libraryFilter.clear()
        selectedReport = entry
        libraryVisible = true
    }

    function openChats() {
        if (privateWindow)
            return
        libraryMode = "chats"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("chats")
        libraryVisible = true
    }

    function openDownloads(settingsMode) {
        libraryMode = "downloads"
        selectedReport = null
        downloadsPane.settingsMode = settingsMode
        librarySection.currentIndex = librarySection.indexOfValue("downloads")
        libraryVisible = true
    }

    function openSitePermissions() {
        if (privateWindow)
            return
        libraryMode = "permissions"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("permissions")
        libraryVisible = true
    }

    function openHelp() {
        libraryMode = "help"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("help")
        libraryVisible = true
    }

    function openSettings(section = "") {
        libraryMode = "settings"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("settings")
        settingsPane.initialSection = section || ""
        libraryVisible = true
        if (section)
            settingsPane.openSection(section)
    }

    function openPrivacy() {
        libraryMode = "privacy"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("privacy")
        libraryVisible = true
    }

    function openMcp() {
        libraryMode = "mcp"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("mcp")
        libraryVisible = true
    }

    function openProjects() {
        libraryMode = "projects"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("projects")
        libraryVisible = true
    }

    function openExtensions() {
        libraryMode = "extensions"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("extensions")
        libraryVisible = true
    }

    function configuredShortcut(action, fallback) {
        return typeof browserSettings !== "undefined" && browserSettings && browserSettings.shortcuts[action]
            ? browserSettings.shortcuts[action] : fallback
    }

    function sitePermissionLabel(type) {
        switch (type) {
        case WebEnginePermission.MediaAudioCapture: return qsTr("Microphone")
        case WebEnginePermission.MediaVideoCapture: return qsTr("Camera")
        case WebEnginePermission.MediaAudioVideoCapture: return qsTr("Camera and microphone")
        case WebEnginePermission.DesktopVideoCapture: return qsTr("Screen sharing")
        case WebEnginePermission.DesktopAudioVideoCapture: return qsTr("Screen sharing with audio")
        case WebEnginePermission.MouseLock: return qsTr("Pointer lock")
        case WebEnginePermission.Notifications: return qsTr("Notifications")
        case WebEnginePermission.Geolocation: return qsTr("Location")
        case WebEnginePermission.ClipboardReadWrite: return qsTr("Clipboard")
        case WebEnginePermission.LocalFontsAccess: return qsTr("Local fonts")
        default: return qsTr("Browser capability")
        }
    }

    function requestSitePermission(permission, tabId) {
        const view = tabPage(tabId)
        if (!permission.isValid || !view || view.scopeUrl || permissionRequest) {
            permission.deny()
            return
        }
        const decision = privateWindow ? "" : workspace.sitePermission(permission.origin, permission.permissionType)
        if (decision === "allow") {
            permission.grant()
            view.markCaptureGranted(permission.permissionType)
        } else if (decision === "block") {
            permission.deny()
        } else {
            permissionRequest = permission
            permissionTabId = tabId
            permissionRevision = view.revision
            rememberPermission.checked = false
            permissionDialog.open()
        }
    }

    function finishSitePermission(allow, remember) {
        const permission = permissionRequest
        permissionRequest = null
        if (!permission?.isValid)
            return
        const view = tabPage(permissionTabId)
        if (!view || view.scopeUrl || view.revision !== permissionRevision) {
            permission.deny()
            return
        }
        if (remember && !privateWindow && workspace.canRememberSitePermission(permission.permissionType)
            && !workspace.setSitePermission(permission.origin, permission.permissionType, allow ? "allow" : "block"))
            browserStatus = qsTr("Could not save the site permission.")
        if (allow) {
            permission.grant()
            view.markCaptureGranted(permission.permissionType)
        } else {
            permission.deny()
        }
    }

    function openTaskHistory() {
        libraryMode = "runs"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("runs")
        libraryFilter.clear()
        libraryVisible = true
    }

    function resumeChat(id) {
        if (companion.openChat(id)) {
            companionVisible = true
            libraryVisible = false
        }
    }

    function firstTabFor(owner) {
        for (let index = 0; index < tabs.count; index++)
            if (tabs.get(index).ownerChat === owner)
                return index
        return -1
    }

    function showRegularTab() {
        const last = tabIndex(lastRegularTab)
        const next = last >= 0 && !tabs.get(last).ownerChat ? last : firstTabFor("")
        if (next >= 0) {
            selectIndex(next)
            return true
        }
        return openTab("", true, null) >= 0
    }

    function requireProvider() {
        if (!setupDeferred)
            return true
        providerOnboardingDialog.open()
        return false
    }

    function toggleCompanion() {
        if (companionVisible && chatLayout !== "side") {
            const wasLibrary = libraryVisible
            if (!showRegularTab())
                return
            libraryVisible = wasLibrary
        }
        companionVisible = !companionVisible
    }

    function toggleChatWorkspace() {
        if (companionVisible && chatLayout !== "side" && !libraryVisible) {
            showRegularTab()
            return
        }
        companionVisible = true
        libraryVisible = false
        chatLayout = "full"
    }

    function toggleChatPages() {
        const index = companion.chatId ? firstTabFor(companion.chatId) : -1
        if (index < 0)
            return
        if (chatLayout === "pages" || chatLayout === "wide") {
            chatLayout = "full"
        } else {
            selectIndex(activeOwner === companion.chatId ? activeIndex : index)
        }
    }

    function addChatPage() {
        if (tabs.count < 30 && companion.ensureSavedChat())
            openTab("", true, null, "", false, false, null, companion.chatId)
    }

    function openCompanionPage(address) {
        const owner = chatLayout !== "side" ? companion.chatId : ""
        return openTab(address, true, null, "", false, false, null, owner)
    }

    function openComparisonTabs(urls, owner) {
        if (!urls || !urls.length)
            return { opened: 0, message: "" }
        const unique = []
        const seen = {}
        for (let i = 0; i < urls.length; i++) {
            const raw = String(urls[i] || "").trim()
            if (!raw || seen[raw] || !workspace.isWebUrl(raw))
                continue
            seen[raw] = true
            unique.push(raw)
        }
        if (!unique.length)
            return { opened: 0, message: "" }
        let opened = 0
        for (let i = 0; i < unique.length; i++) {
            const id = openTab(unique[i], i === 0, null, "", false, false, null, owner)
            if (id < 0)
                break
            opened++
        }
        let message
        if (opened > 0) {
            message = opened === unique.length
                ? qsTr("Opened %n tab(s).", "", opened)
                : qsTr("Opened %1 of %2 tabs (tab limit reached).").arg(opened).arg(unique.length)
        } else {
            message = qsTr("Could not open comparison tabs (tab limit reached).")
        }
        return { opened, message }
    }

    function toggleWidePages() {
        chatLayout = chatLayout === "wide" ? "pages" : "wide"
    }

    function canMoveToChat(id) {
        const row = tabs.get(tabIndex(id))
        return Boolean(row) && !row.ownerChat && !row.pinned && !row.workerOrigin
            && !privateWindow && !companion.running
    }

    function moveToChat(id) {
        if (!canMoveToChat(id) || !companion.ensureSavedChat())
            return
        const index = tabIndex(id)
        if (id === activeTabId || id === splitTabId)
            splitTabId = -1
        tabs.setProperty(index, "ownerChat", companion.chatId)
        tabs.setProperty(index, "groupId", -1)
        relocateTab(index, tabs.count - 1)
        dropEmptyGroups()
        chooseTab(id)
        saveSession()
    }

    function returnToTabs(id) {
        const index = tabIndex(id)
        if (index < 0 || !tabs.get(index).ownerChat || companion.running)
            return
        if (id === activeTabId || id === splitTabId)
            splitTabId = -1
        tabs.setProperty(index, "ownerChat", "")
        chooseTab(id)
        saveSession()
    }

    function releaseChatPages(id) {
        for (let index = 0; index < tabs.count; index++)
            if (tabs.get(index).ownerChat === id)
                tabs.setProperty(index, "ownerChat", "")
        saveSession()
    }

    function dictateToCompanion() {
        if (privateWindow)
            return
        openMeetings()
        meetingsPane.openRecorder(true)
    }

    Connections {
        target: meetings
        function onDictated(words) {
            win.companionVisible = true
            win.libraryVisible = false
            companion.insertDictation(words)
        }
    }

    Connections {
        target: workspace
        function onSavedDelegationsChanged() {
            const id = win.selectedReport?.planId
            if (id && !win.selectedReport?.runKey)
                win.selectedReport = workspace.savedDelegations.find(entry => entry.planId === id) || null
        }
    }

    BrowserPermissionsDialog {
        id: browserPermissionsDialog
        parent: Overlay.overlay
        shell: win
        agent: companion
    }

    DelegatedRuns {
        id: delegatedRuns
        objectName: "delegatedRuns"
        shell: win
        onRowsChanged: {
            const selected = win.selectedReport
            if (selected?.runKey)
                win.selectedReport = rows.find(entry => entry.runKey === selected.runKey)
                    || workspace.savedDelegations.find(entry => entry.planId === selected.planId) || null
        }
    }

    Connections {
        target: win.privateWindow ? null : workspaceContext
        function onChanged() { companion.clearWorkspaceContext(true) }
    }

    function reviewWorkspaceContext() {
        if (privateWindow)
            return
        workspaceContext.refresh()
        contextDialog.open()
    }

    Dialog {
        id: contextDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(640, win.width - 44)
        height: Math.min(640, win.height - 44)
        modal: true
        title: qsTr("Workspace context")

        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Choose what to attach. This preview replaces saved memory for one message. The local file stays complete.")
            }
            TextField {
                Layout.fillWidth: true
                readOnly: true
                selectByMouse: true
                text: win.privateWindow ? "" : workspaceContext.path
                Accessible.name: qsTr("Context file path")
            }
            Flow {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: [
                        { key: "tasks", label: qsTr("Tasks") },
                        { key: "projects", label: qsTr("Projects") },
                        { key: "notes", label: qsTr("Profile notes") },
                        { key: "meetings", label: qsTr("Meeting points") }
                    ]
                    delegate: CheckBox {
                        required property var modelData
                        objectName: "contextInclude-" + modelData.key
                        text: modelData.label
                        checked: true
                        onToggled: workspaceContext.setIncluded(modelData.key, checked)
                    }
                }
            }
            Label {
                visible: Boolean(text)
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: win.privateWindow ? "" : workspaceContext.failed
                    ? qsTr("Could not update the file. An older copy may remain on disk.")
                    : workspaceContext.truncated ? qsTr("Some sections were shortened to fit. Review the excerpt below.") : ""
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true
                TextArea {
                    id: contextPreview
                    objectName: "contextPreview"
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    text: win.privateWindow ? "" : workspaceContext.preview
                    onTextChanged: cursorPosition = 0
                    placeholderText: length ? "" : qsTr("No content selected. Choose another section or add a task or note.")
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    text: qsTr("Edit profile notes")
                    onClicked: {
                        contextDialog.close()
                        win.openMemory()
                    }
                }
                Item { Layout.fillWidth: true }
                Button { text: qsTr("Close"); onClicked: contextDialog.close() }
                Button {
                    objectName: "attachWorkspaceContext"
                    text: qsTr("Attach to chat")
                    highlighted: true
                    enabled: contextPreview.length > 0 && !companion.running
                    onClicked: {
                        win.companionVisible = true
                        companion.attachWorkspaceContext(contextPreview.text)
                        contextDialog.close()
                    }
                }
            }
        }
        onOpened: contextPreview.cursorPosition = 0
    }

    function useMeetingTranscript(id, title, text) {
        companionVisible = true
        companion.attachMeeting(id, title, text)
    }

    function scheduleResearch(question) {
        if (privateWindow)
            return
        libraryMode = "routines"
        selectedReport = null
        librarySection.currentIndex = librarySection.indexOfValue("routines")
        libraryVisible = true
        routinesPane.openDraft(question)
    }

    function openReportChat() {
        const chat = chatHistory.chat(selectedReport?.chatId || "")
        if (chat.archived)
            browserStatus = qsTr("Restore the conversation from Archived chats to continue it.")
        else if (chat.id)
            resumeChat(chat.id)
        else
            browserStatus = qsTr("The conversation for this report was deleted.")
    }

    function openSavedPlan() {
        const row = selectedReport
        if (!row)
            return
        const chat = chatHistory.chat(row.chatId || "")
        if (chat.archived) {
            browserStatus = qsTr("Restore the conversation from Archived chats to continue it.")
            return
        }
        if (row.runKey) {
            resumeChat(row.chatId)
        } else if (companion.reviewSavedPlan(row.planId)) {
            companionVisible = true
            libraryVisible = false
        }
    }

    function exportSelectedReport(pdf) {
        const path = workspace.exportReport(selectedReport.title, selectedReport.body, pdf, selectedReport.table || {})
        browserStatus = path ? qsTr("Exported to %1").arg(path) : qsTr("Could not export the report.")
    }

    function exportSelectedReportHtml(slides) {
        const table = selectedReport.table || {}
        const path = slides
            ? workspace.exportReportSlides(selectedReport.title, selectedReport.body, table)
            : workspace.exportReportHtml(selectedReport.title, selectedReport.body, table)
        browserStatus = path ? qsTr("Exported to %1").arg(path) : qsTr("Could not export the report.")
    }

    function handleJsDialog(request) {
        if (!request)
            return
        if (pendingJsDialog) {
            pendingJsDialog.dialogReject()
            pendingJsDialog = null
        }
        request.accepted = true
        pendingJsDialog = request
        jsDialogPromptField.text = request.defaultText || ""
        jsDialog.open()
    }

    function evaluateIdleTabs() {
        if (typeof tabLifecycle === "undefined" || !tabLifecycle)
            return
        const entries = []
        for (let i = 0; i < tabs.count; i++) {
            const row = tabs.get(i)
            const view = viewAt(i)
            entries.push({
                tabId: row.tabId,
                active: row.tabId === activeTabId,
                split: splitVisible && row.tabId === splitTabId,
                pinned: Boolean(row.pinned),
                audible: Boolean(view?.audible),
                capturingMedia: Boolean(view?.capturingMedia),
                worker: Boolean(row.workerOrigin),
                initialized: Boolean(row.initialized)
            })
        }
        tabLifecycle.evaluateTabs(entries)
    }

    function matchesLibrary(items, query, includeBody) {
        const word = query.trim().toLowerCase()
        return word ? items.filter(entry => [entry.title, entry.url, entry.goal, includeBody ? entry.body : "",
            includeBody && entry.table ? workspace.tableText(entry.table) : ""].some(value =>
            String(value || "").toLowerCase().includes(word))) : items
    }

    ListModel { id: tabs }
    property var regularProfile: null
    property var workerProfile: null

    WebEngineProfilePrototype {
        id: regularProfilePrototype
        storageName: win.privateWindow ? "" : ("Waypoint-" + profileName)
        persistentCookiesPolicy: win.privateWindow
            ? WebEngineProfile.NoPersistentCookies
            : WebEngineProfile.AllowPersistentCookies
        // A signed-in worker shares this profile. Route every permission through the view's policy.
        persistentPermissionsPolicy: WebEngineProfile.AskEveryTime
    }

    WebEngineProfilePrototype {
        id: workerProfilePrototype
        persistentPermissionsPolicy: WebEngineProfile.AskEveryTime
    }

    Connections {
        target: win.regularProfile
        enabled: Boolean(win.regularProfile)
        function onDownloadRequested(download) { downloadsPane.request(download) }
        function onDownloadFinished(download) { downloadsPane.finish(download) }
    }

    Connections {
        target: win.workerProfile
        enabled: Boolean(win.workerProfile)
        function onDownloadRequested(download) { download.cancel() }
    }

    function tabIndex(id) {
        for (let i = 0; i < tabs.count; i++)
            if (tabs.get(i).tabId === id)
                return i
        return -1
    }
    function viewAt(index) {
        const loader = tabViews.itemAt(index) as Loader
        return loader?.item ?? null
    }
    function tabPage(id) {
        const index = tabIndex(id)
        return viewAt(index)
    }
    function canUseTab(id) {
        const index = tabIndex(id)
        const row = index >= 0 ? tabs.get(index) : null
        return Boolean(row) && (!row.ownerChat || row.ownerChat === companion.chatId)
    }
    function visiblePageContext() {
        if (viewEpoch <= 0 || !browserVisible || libraryVisible)
            return []
        const ids = splitVisible ? [activeTabId, splitTabId] : [activeTabId]
        return ids.map(id => {
            const view = tabPage(id)
            return view && workspace.isWebUrl(view.url) ? {
                id, url: String(view.url), revision: view.revision,
                title: (view.title || String(view.url).split(/[?#]/)[0]).slice(0, 180)
            } : null
        }).filter(Boolean)
    }

    function tabMetadata(topLevelOnly = false, query = "") {
        const result = []
        const addressMatches = []
        for (let i = 0; i < tabs.count; i++) {
            const row = tabs.get(i)
            if (topLevelOnly && (row.ownerChat || row.workerOrigin))
                continue
            const view = viewAt(i)
            if ((!row.ownerChat || row.ownerChat === companion.chatId) && view && workspace.isWebUrl(view.url)) {
                const url = String(view.url).split(/[?#]/)[0]
                const title = topLevelOnly ? view.title || row.heading : row.heading
                const entry = { id: row.tabId, title: title.slice(0, 100), page: url.slice(0, 450) }
                if (!query || title.toLowerCase().includes(query))
                    result.push(entry)
                else if (url.toLowerCase().includes(query))
                    addressMatches.push(entry)
                if (result.length === 16)
                    break
            }
        }
        return result.concat(addressMatches).slice(0, 16)
    }
    function toggleSplit() {
        if (splitTabId >= 0) {
            splitTabId = -1
            return
        }
        for (let offset = 1; offset < tabs.count; offset++) {
            const index = (activeIndex + offset) % tabs.count
            if (tabs.get(index).ownerChat === activeOwner && viewAt(index)) {
                splitTabId = tabs.get(index).tabId
                libraryVisible = false
                return
            }
        }
    }

    function canSplitTab(id) {
        const index = tabIndex(id)
        if (index < 0 || id === activeTabId || tabs.count < 2)
            return false
        const row = tabs.get(index)
        return Boolean(row) && row.ownerChat === activeOwner
    }

    function splitWithTab(id) {
        if (!canSplitTab(id))
            return false
        const index = tabIndex(id)
        const row = tabs.get(index)
        const group = tabGroup(row.groupId)
        if (group?.collapsed)
            updateTabGroup(group.id, { collapsed: false })
        splitTabId = id
        libraryVisible = false
        saveSession()
        return true
    }

    function tabWebUrl(id) {
        const index = tabIndex(id)
        if (index < 0)
            return ""
        const row = tabs.get(index)
        if (!row || row.workerOrigin)
            return ""
        const view = viewAt(index)
        const raw = view && workspace.isWebUrl(view.url) ? String(view.url) : String(row.initialUrl || "")
        return workspace.isWebUrl(raw) ? raw : ""
    }

    function canMoveTabToNewWindow(id) {
        return Boolean(tabWebUrl(id))
    }

    function moveTabToNewWindow(id) {
        const index = tabIndex(id)
        if (index < 0)
            return false
        const url = tabWebUrl(id)
        if (!url)
            return false
        if (typeof windowLauncher === "undefined" || !windowLauncher)
            return false
        if (!windowLauncher.openWindow(url, win.privateWindow)) {
            browserStatus = qsTr("Could not open a new window.")
            return false
        }
        closeTab(index)
        return true
    }

    function handleMenuAction(actionId) {
        switch (String(actionId || "")) {
        case "settings":
            openSettings("")
            return true
        case "help":
            openHelp()
            return true
        case "newTab":
            openTab("", true, null)
            return true
        case "newPrivateWindow":
            return typeof windowLauncher !== "undefined" && Boolean(windowLauncher)
                && windowLauncher.openPrivateWindow()
        case "reopenClosedTab":
            if (win.closedTabs.length > 0) {
                const tab = win.closedTabs[win.closedTabs.length - 1]
                const owner = tab.ownerChat === companion.chatId ? tab.ownerChat : ""
                if (win.openTab(tab.url, true, null, "", false, tab.pinned, tab.group, owner) >= 0) {
                    win.closedTabs = win.closedTabs.slice(0, -1)
                    win.saveSession()
                    return true
                }
            }
            return false
        case "closeTab":
            if (win.libraryVisible)
                win.libraryVisible = false
            else if (win.browserVisible)
                win.closeTab(win.activeIndex)
            else
                win.toggleChatWorkspace()
            return true
        case "find":
            if (win.page !== null) {
                findBar.open()
                return true
            }
            return false
        case "focusAddressBar":
            if (!win.browserVisible)
                win.showRegularTab()
            addressField.forceActiveFocus()
            addressField.selectAll()
            return true
        case "reload":
            if (win.page !== null) {
                win.page.reload()
                return true
            }
            return false
        case "toggleSplit":
            if (win.browserVisible && tabs.count > 1) {
                win.toggleSplit()
                return true
            }
            return false
        case "toggleCompanion":
            win.toggleCompanion()
            return true
        case "toggleSidebar":
            if (!win.privateWindow) {
                if (win.canDockSidebar)
                    win.showSidebar = !win.showSidebar
                else if (sideDrawer.opened)
                    sideDrawer.close()
                else
                    sideDrawer.open()
                return true
            }
            return false
        case "floatingDashboard":
            win.toggleFloatingDashboard()
            return true
        case "back":
            if (win.page?.canGoBack) {
                win.page.goBack()
                return true
            }
            return false
        case "forward":
            if (win.page?.canGoForward) {
                win.page.goForward()
                return true
            }
            return false
        case "universalSearch":
            win.openWorkspaceSearch()
            return true
        default:
            return false
        }
    }

    function selectIndex(index) {
        const row = tabs.get(index)
        if (!row)
            return
        if (row.ownerChat && row.ownerChat !== companion.chatId)
            return
        const group = tabGroup(row.groupId)
        if (group?.collapsed)
            updateTabGroup(group.id, { collapsed: false })
        const previous = activeTabId
        if (row.ownerChat !== activeOwner)
            splitTabId = -1
        else if (row.tabId === splitTabId)
            splitTabId = previous
        activeIndex = index
        libraryVisible = false
        if (row.ownerChat) {
            companionVisible = true
            if (chatLayout !== "wide")
                chatLayout = "pages"
        } else {
            lastRegularTab = row.tabId
            chatLayout = "side"
        }
    }

    function chooseTab(id) {
        const index = tabIndex(id)
        if (index < 0)
            return false
        selectIndex(index)
        return true
    }
    function pinnedCount() {
        let count = 0
        for (let i = 0; i < tabs.count; i++)
            if (tabs.get(i).pinned)
                count++
        return count
    }

    function tabGroup(id) {
        return tabGroups.find(group => group.id === id) || null
    }

    function lastGroupIndex(id, exceptIndex = -1) {
        if (!(id > 0))
            return -1
        for (let index = tabs.count - 1; index >= 0; index--)
            if (index !== exceptIndex && tabs.get(index).groupId === id)
                return index
        return -1
    }

    function updateTabGroup(id, changes) {
        tabGroups = tabGroups.map(group => group.id === id ? Object.assign({}, group, changes) : group)
        saveSession()
    }

    function dropEmptyGroups() {
        tabGroups = tabGroups.filter(group => lastGroupIndex(group.id) >= 0)
    }

    function addTabGroup(tabId, name, color) {
        const index = tabIndex(tabId)
        if (index < 0 || !name.trim() || tabs.get(index).pinned || tabs.get(index).workerOrigin || tabs.get(index).ownerChat)
            return
        const id = nextGroupId++
        tabGroups = [...tabGroups, { id, name: name.trim(), color, collapsed: false }]
        changeTabGroup(tabId, id)
    }

    function changeTabGroup(tabId, groupId) {
        const index = tabIndex(tabId)
        if (index < 0)
            return
        const tab = tabs.get(index)
        if (tab.pinned || tab.workerOrigin || tab.ownerChat || tab.groupId === groupId || (groupId > 0 && !tabGroup(groupId)))
            return
        const oldGroup = tab.groupId
        const peer = lastGroupIndex(groupId, index)
        const last = peer >= 0 ? peer : lastGroupIndex(oldGroup, index)
        tabs.setProperty(index, "groupId", groupId)
        if (last >= 0)
            relocateTab(index, last < index ? last + 1 : last)
        dropEmptyGroups()
        saveSession()
    }

    function ungroupTabs(id) {
        for (let index = 0; index < tabs.count; index++)
            if (tabs.get(index).groupId === id)
                tabs.setProperty(index, "groupId", -1)
        dropEmptyGroups()
        saveSession()
    }

    function dragTabTo(tabId, targetId, after) {
        const from = tabIndex(tabId)
        const to = tabIndex(targetId)
        if (from < 0 || to < 0 || from === to)
            return
        const source = tabs.get(from)
        const target = tabs.get(to)
        if (source.pinned !== target.pinned || source.ownerChat !== target.ownerChat
                || (source.workerOrigin && target.groupId > 0))
            return
        tabs.setProperty(from, "groupId", target.groupId)
        relocateTab(from, to + (after ? 1 : 0) - (from < to ? 1 : 0))
        dropEmptyGroups()
        saveSession()
    }

    function nextVisibleTab() {
        for (let offset = 1; offset < tabs.count; offset++) {
            const index = (activeIndex + offset) % tabs.count
            if (tabs.get(index).ownerChat === activeOwner && !tabGroup(tabs.get(index).groupId)?.collapsed) {
                selectIndex(index)
                return
            }
        }
    }

    function relocateTab(index, destination) {
        if (index === destination)
            return
        const selected = activeTabId
        tabs.move(index, destination, 1)
        activeIndex = tabIndex(selected)
    }

    function canMoveTab(index, offset) {
        const adjacent = index + offset
        return index >= 0 && index < tabs.count && adjacent >= 0 && adjacent < tabs.count
            && tabs.get(adjacent).pinned === tabs.get(index).pinned
            && tabs.get(adjacent).groupId === tabs.get(index).groupId
            && tabs.get(adjacent).ownerChat === tabs.get(index).ownerChat
    }

    function moveTab(id, offset) {
        const index = tabIndex(id)
        if (!canMoveTab(index, offset))
            return
        relocateTab(index, index + offset)
        saveSession()
    }

    function tabPreviewInfo(tabId) {
        const index = tabIndex(tabId)
        if (index < 0)
            return { title: "", host: "", url: "", badges: [], summary: "", capturingMic: false, capturingCamera: false, capturingScreen: false, audible: false, muted: false, suspended: false }
        const row = tabs.get(index)
        const view = viewAt(index)
        const rawUrl = view ? String(view.url || "") : String(row.initialUrl || "")
        let host = ""
        if (rawUrl) {
            const match = rawUrl.match(/^https?:\/\/([^\/?#]+)/i)
            host = match ? match[1] : rawUrl
        }
        void lifecycleRevision
        const suspended = typeof tabLifecycle !== "undefined" && Boolean(tabLifecycle) && tabLifecycle.isSuspended(tabId)
        const capturingMic = Boolean(view?.capturingMic)
        const capturingCamera = Boolean(view?.capturingCamera)
        const capturingScreen = Boolean(view?.capturingScreen)
        const audible = Boolean(view?.audible)
        const muted = Boolean(view?.muted)
        const group = tabGroup(row.groupId)
        const badges = []
        if (capturingScreen)
            badges.push(qsTr("Sharing screen"))
        if (capturingCamera)
            badges.push(qsTr("Camera active"))
        if (capturingMic)
            badges.push(qsTr("Microphone active"))
        if (muted)
            badges.push(qsTr("Muted"))
        else if (audible)
            badges.push(qsTr("Playing audio"))
        if (suspended)
            badges.push(qsTr("Suspended"))
        if (row.pinned)
            badges.push(qsTr("Pinned"))
        if (group?.name)
            badges.push(group.name)
        if (row.workerOrigin)
            badges.push(qsTr("Worker"))
        const title = row.heading || qsTr("New tab")
        const lines = [title]
        if (host)
            lines.push(host)
        if (badges.length)
            lines.push(badges.join(" · "))
        return {
            title: title,
            host: host,
            url: rawUrl,
            badges: badges,
            summary: lines.join("\n"),
            capturingMic: capturingMic,
            capturingCamera: capturingCamera,
            capturingScreen: capturingScreen,
            audible: audible,
            muted: muted,
            suspended: suspended
        }
    }

    function mediaCaptureBannerText(view) {
        if (!view || !view.capturingMedia)
            return ""
        const kinds = []
        if (view.capturingScreen)
            kinds.push(qsTr("Screen"))
        if (view.capturingCamera)
            kinds.push(qsTr("Camera"))
        if (view.capturingMic)
            kinds.push(qsTr("Mic"))
        return qsTr("● %1 · Stop").arg(kinds.join(" & "))
    }

    function toggleTabMute(id) {
        const view = tabPage(id)
        if (view)
            view.muted = !view.muted
    }

    function toggleTabPin(id) {
        const index = tabIndex(id)
        if (index < 0)
            return
        const tab = tabs.get(index)
        if (tab.workerOrigin || tab.ownerChat)
            return
        const pinned = !tab.pinned
        tabs.setProperty(index, "pinned", pinned)
        tabs.setProperty(index, "groupId", -1)
        relocateTab(index, pinnedCount() - (pinned ? 1 : 0))
        dropEmptyGroups()
        saveSession()
    }

    function openTabOptions(id, anchor) {
        tabOptionsMenu.targetTab = id
        showOptions(tabOptionsMenu, anchor)
    }

    function openTabGroupOptions(id, anchor) {
        groupOptionsMenu.targetGroup = id
        showOptions(groupOptionsMenu, anchor)
    }

    function showOptions(menu, anchor) {
        const point = anchor.mapToItem(menu.parent, 0, anchor.height)
        menu.x = point.x
        menu.y = point.y
        menu.open()
    }

    function openTab(address, select, windowRequest, workerOrigin, useSiteSignIns, pinned = false, savedGroup = null, ownerChat = "") {
        const value = address ? String(address) : ""
        if (value && !workspace.isWebUrl(value))
            return -1
        if (tabs.count >= 30)
            return -1
        const id = nextTabId++
        const selected = activeTabId
        const groupId = !pinned && !workerOrigin && savedGroup?.id > 0 ? savedGroup.id : -1
        if (groupId > 0 && !tabGroup(groupId)) {
            tabGroups = [...tabGroups, savedGroup]
            nextGroupId = Math.max(nextGroupId, groupId + 1)
        }
        const last = lastGroupIndex(groupId)
        const index = pinned ? pinnedCount() : last >= 0 ? last + 1 : tabs.count
        tabs.insert(index, {
            tabId: id, heading: "", initialUrl: value, initialized: Boolean(value || windowRequest),
            workerOrigin: workerOrigin ? String(workerOrigin) : "",
            workerUsesSignIns: Boolean(workerOrigin && useSiteSignIns && !privateWindow),
            pinned, groupId, ownerChat
        })
        if (select)
            selectIndex(index)
        else if (selected >= 0)
            activeIndex = tabIndex(selected)
        const item = tabPage(id)
        if (windowRequest && item)
            item.acceptAsNewWindow(windowRequest)
        if (select) {
            libraryVisible = false
            if (!value && !windowRequest)
                addressField.forceActiveFocus()
        }
        return id
    }
    function closeTab(index) {
        const row = tabs.get(index)
        if (!row)
            return
        // Preserve the other visible page when closing either side of a split.
        const partner = row.tabId === activeTabId && splitVisible ? splitTabId : -1
        if (row.tabId === splitTabId || row.tabId === activeTabId)
            splitTabId = -1
        const view = tabPage(row.tabId)
        if (view && workspace.isWebUrl(view.url))
            if (!row.workerOrigin)
                closedTabs = [...closedTabs.slice(-19), {
                    url: String(view.url), pinned: row.pinned, group: tabGroup(row.groupId), ownerChat: row.ownerChat
                }]
        const owner = row.ownerChat
        const selected = row.tabId === activeTabId
        if (tabs.count === 1)
            openTab("", false, null)
        if (typeof tabLifecycle !== "undefined" && tabLifecycle)
            tabLifecycle.removeTab(row.tabId)
        const previousIndex = activeIndex
        tabs.remove(index)
        activeIndex = Math.max(0, Math.min(tabs.count - 1, previousIndex - (index < previousIndex ? 1 : 0)))
        if (partner >= 0) {
            chooseTab(partner)
        } else if (selected) {
            const remaining = firstTabFor(owner)
            if (tabs.get(activeIndex)?.ownerChat !== owner) {
                if (remaining >= 0)
                    selectIndex(remaining)
                else {
                    showRegularTab()
                    if (owner)
                        chatLayout = "full"
                }
            }
        }
        dropEmptyGroups()
        saveSession()
    }
    // Coalesce selection, redirects and in-page URL changes. Structural edits
    // and a normal close still checkpoint immediately.
    Timer { id: sessionTimer; interval: 200; onTriggered: win.saveSession() }
    function scheduleSessionSave() {
        if (sessionReady && !privateWindow && !sessionTimer.running)
            sessionTimer.start()
    }
    onSplitTabIdChanged: scheduleSessionSave()

    function saveSession() {
        if (!sessionReady || privateWindow)
            return
        sessionTimer.stop()
        const entries = []
        for (let i = 0; i < tabs.count; i++) {
            const tab = tabs.get(i)
            const view = viewAt(i)
            const address = view && workspace.isWebUrl(view.url) ? view.url : tab.initialUrl
            if (!tab.workerOrigin && workspace.isWebUrl(address)) {
                const entry = { url: String(address), pinned: tab.pinned }
                if (tab.ownerChat)
                    entry.ownerChat = tab.ownerChat
                else if (tab.tabId === activeTabId)
                    entry.active = true
                else if (tab.tabId === splitTabId)
                    entry.split = true
                const group = tabGroup(tab.groupId)
                if (group)
                    entry.group = group
                entries.push(entry)
            }
        }
        workspace.sessionTabs = entries
    }
    function navigate(value) {
        const address = value.trim().toLowerCase()
        if (address === "waypoint://downloads" || address === "waypoint://settings/downloads") {
            openDownloads(address === "waypoint://settings/downloads")
            return
        }
        if (address === "waypoint://settings/site-permissions") {
            openSitePermissions()
            return
        }
        if (address === "waypoint://settings/ai-permissions") {
            openBrowserPermissions()
            return
        }
        if (address === "waypoint://settings/memory") {
            openMemory()
            return
        }
        if (address === "waypoint://team-memory") {
            openTeamMemory()
            return
        }
        if (address === "waypoint://settings/usage") {
            openUsage()
            return
        }
        if (address === "waypoint://skills") {
            openSkills()
            return
        }
        if (address === "waypoint://meetings" || address === "waypoint://calendar"
                || address === "waypoint://routines" || address === "waypoint://agents") {
            if (privateWindow)
                return
            if (address === "waypoint://meetings")
                openMeetings()
            else if (address === "waypoint://calendar")
                showCalendar()
            else {
                openDashboardLibrary("routines")
                routinesPane.showList(address === "waypoint://agents")
            }
            return
        }
        if (address === "waypoint://settings") {
            openSettings("")
            return
        }
        if (address === "waypoint://help") {
            openHelp()
            return
        }
        if (address === "waypoint://settings/import") {
            openSettings("import")
            return
        }
        if (address === "waypoint://settings/privacy") {
            openPrivacy()
            return
        }
        if (address === "waypoint://settings/mcp") {
            openMcp()
            return
        }
        if (address === "waypoint://projects") {
            openProjects()
            return
        }
        if (address === "waypoint://settings/extensions") {
            openExtensions()
            return
        }
        if (address === "waypoint://settings/models") {
            companionVisible = true
            companion.openModelPicker(false)
            return
        }
        if (address === "waypoint://settings/providers") {
            providerOnboardingDialog.open()
            return
        }
        if (address === "waypoint://onboarding") {
            openProfileOnboarding(false)
            return
        }
        if (address === "waypoint://chats") {
            openChats()
            return
        }
        const url = workspace.destination(value)
        if (!workspace.isWebUrl(url)) {
            addressField.selectAll()
            return
        }
        libraryVisible = false
        if (!page) {
            const row = tabs.get(activeIndex)
            tabs.setProperty(activeIndex, "initialUrl", String(url))
            tabs.setProperty(activeIndex, "initialized", true)
            tabPage(row.tabId)?.forceActiveFocus()
        } else {
            page.url = url
            page.forceActiveFocus()
        }
    }
    Component.onCompleted: {
        regularProfile = regularProfilePrototype.instance()
        if (!win.privateWindow && typeof siteDataManager !== "undefined" && siteDataManager)
            siteDataManager.attachProfile(regularProfile)
        if (regularProfile)
            regularProfile.objectName = "regularProfile"
        workerProfile = workerProfilePrototype.instance()
        if (typeof contentBlocker !== "undefined" && contentBlocker) {
            contentBlocker.attachToProfile(regularProfile)
            contentBlocker.attachToProfile(workerProfile)
        }
        if (!privateWindow && typeof extensionRegistry !== "undefined" && extensionRegistry)
            extensionRegistry.attachProfile(regularProfile)
        const interrupted = !privateWindow && workspace.beginSession()
        const previous = !privateWindow && startupBehavior === "restore" ? workspace.sessionTabs : []
        if (interrupted && previous.length) {
            recoveryDialog.entries = previous
            recoveryDialog.open()
        } else {
            startSession(previous)
        }
    }

    readonly property string startupBehavior: !privateWindow && typeof browserSettings !== "undefined" && browserSettings
        ? browserSettings.startupBehavior : "restore"

    function startSession(restored) {
        if (sessionReady)
            return
        let primary = -1
        let secondary = -1
        for (const tab of restored) {
            const owner = tab.ownerChat && chatHistory.chat(tab.ownerChat).id ? tab.ownerChat : ""
            const id = openTab(tab.url, false, null, "", false, tab.pinned, tab.group, owner)
            if (tab.active)
                primary = id
            if (tab.split)
                secondary = id
        }
        let launched = false
        for (const address of startupPages) {
            if (openTab(workspace.destination(address), true, null) >= 0)
                launched = true
        }
        if (!tabs.count) {
            const home = startupBehavior === "homepage" ? browserSettings.homepage : ""
            openTab(home, true, null)
            if (!home && !privateWindow && !companion.chatId && !companion.draftText)
                companionVisible = false
        }
        if (!launched) {
            const regular = firstTabFor("")
            if (primary >= 0)
                activeIndex = tabIndex(primary)
            else if (regular >= 0)
                activeIndex = regular
            if (primary >= 0 && secondary >= 0)
                splitTabId = secondary
        }
        if (activeOwner)
            chatLayout = "full"
        sessionReady = true
        saveSession()
        if (typeof agentProviders !== "undefined" && agentProviders && agentProviders.shouldAutoPromptOnboarding)
            providerOnboardingDialog.open()
    }

    SessionRecoveryDialog {
        id: recoveryDialog
        parent: Overlay.overlay
        onChosen: function(entries) { win.startSession(entries) }
    }
    onClosing: function(event) {
        if (meetings.captureActive) {
            event.accepted = false
            openMeetings()
            return
        }
        // Closing the chooser leaves the previous checkpoint intact.
        if (sessionReady && !privateWindow) {
            saveSession()
            workspace.finishSession()
        }
        companion.persistDraft()
        if (floatingDashboard)
            floatingDashboard.close()
        companion.saveReadingPosition()
        companion.cancel()
        delegatedRuns.pauseAll()
        meetings.cancelWork()
        downloadsPane.cancelPending()
    }

    Shortcut {
        sequence: win.configuredShortcut("addressBar", "Ctrl+L")
        onActivated: {
            if (!win.browserVisible)
                win.showRegularTab()
            addressField.forceActiveFocus()
            addressField.selectAll()
        }
    }
    Shortcut { sequence: win.configuredShortcut("split", "Ctrl+Shift+S"); enabled: win.browserVisible && tabs.count > 1; onActivated: win.toggleSplit() }
    Shortcut { sequence: win.configuredShortcut("companion", "Ctrl+J"); onActivated: win.toggleCompanion() }
    Shortcut { sequence: "Ctrl+E"; enabled: chatTabsRow.visible; onActivated: win.toggleChatPages() }
    Shortcut {
        sequence: "Ctrl+Shift+E"
        enabled: win.companionVisible && !win.libraryVisible && Boolean(win.activeOwner)
            && win.activeOwner === companion.chatId
        onActivated: win.toggleWidePages()
    }
    Shortcut { sequence: win.configuredShortcut("chats", "Ctrl+Shift+J"); enabled: !win.privateWindow; onActivated: win.openChats() }
    Shortcut { sequence: win.configuredShortcut("downloads", "Ctrl+Shift+Y"); onActivated: win.openDownloads(false) }
    Shortcut { sequence: win.configuredShortcut("meetings", "Ctrl+Shift+M"); onActivated: win.openMeetings() }
    Shortcut { sequence: win.configuredShortcut("universalSearch", "Ctrl+K"); onActivated: universalSearch.openSearch() }
    Shortcut { sequence: win.configuredShortcut("settings", "Ctrl+,"); onActivated: win.openSettings("") }
    Shortcut { sequence: win.configuredShortcut("newTab", "Ctrl+T"); onActivated: win.openTab("", true, null) }
    Shortcut {
        sequence: win.configuredShortcut("closeTab", "Ctrl+W")
        onActivated: {
            if (win.libraryVisible)
                win.libraryVisible = false
            else if (win.browserVisible)
                win.closeTab(win.activeIndex)
            else
                win.toggleChatWorkspace()
        }
    }
    Shortcut {
        sequence: win.configuredShortcut("reopenTab", "Ctrl+Shift+T")
        enabled: win.closedTabs.length > 0
        onActivated: {
            const tab = win.closedTabs[win.closedTabs.length - 1]
            const owner = tab.ownerChat === companion.chatId ? tab.ownerChat : ""
            if (win.openTab(tab.url, true, null, "", false, tab.pinned, tab.group, owner) >= 0) {
                win.closedTabs = win.closedTabs.slice(0, -1)
                win.saveSession()
            }
        }
    }
    Shortcut { sequence: win.configuredShortcut("reload", "Ctrl+R"); enabled: win.page !== null; onActivated: win.page.reload() }
    Shortcut { sequence: win.configuredShortcut("find", "Ctrl+F"); enabled: win.page !== null; onActivated: findBar.open() }
    Shortcut { sequence: "Alt+Left"; enabled: win.page?.canGoBack ?? false; onActivated: win.page.goBack() }
    Shortcut { sequence: "Alt+Right"; enabled: win.page?.canGoForward ?? false; onActivated: win.page.goForward() }
    Shortcut { sequence: win.configuredShortcut("bookmark", "Ctrl+D"); enabled: win.page !== null && !win.privateWindow; onActivated: workspace.toggleBookmark(win.page.url, win.page.title) }
    Shortcut { sequence: "Ctrl+Tab"; enabled: win.browserVisible && tabs.count > 1; onActivated: win.nextVisibleTab() }

    TaskDetails {
        id: taskDetails
        shell: win
    }
    UniversalSearchDialog {
        id: universalSearch
        shell: win
        tabsModel: tabs
        privateWindow: win.privateWindow
        onActivateResult: function(kind, payload) {
            if (kind === "tab") {
                const idx = win.tabIndex(payload.tabId)
                if (idx >= 0) {
                    win.libraryVisible = false
                    win.selectIndex(idx)
                }
            } else if (kind === "chat") {
                win.resumeChat(payload.id)
            } else if (kind === "meeting") {
                win.openDashboardMeeting(payload.id)
            } else if (kind === "event" && !win.privateWindow) {
                win.showCalendar()
                meetingsPane.revealEvent(payload.id)
            } else if (kind === "task" && !win.privateWindow) {
                taskDetails.showTask(payload.id)
            } else if (kind === "routine" && !win.privateWindow) {
                win.revealRoutine(payload.id)
            } else if (kind === "project") {
                if (typeof libraryProjects !== "undefined" && libraryProjects)
                    libraryProjects.selectProject(payload.id)
                win.openProjects()
            } else if (kind === "url") {
                win.openTab(payload.url, true, null)
            } else if (kind === "report") {
                win.openDashboardLibrary("reports", payload)
            } else if (kind === "skill") {
                win.useSkill(payload)
            } else if (kind === "route") {
                if (payload.route === "waypoint://settings")
                    win.openSettings(payload.id)
                else
                    win.navigate(payload.route)
            }
        }
    }

    Dialog {
        id: permissionDialog
        objectName: "sitePermissionDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Site permission")
        ColumnLayout {
            width: 310
            Label {
                Layout.fillWidth: true
                text: win.permissionRequest ? qsTr("Allow %1 on %2?")
                    .arg(win.sitePermissionLabel(win.permissionRequest.permissionType)).arg(win.permissionRequest.origin) : ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            CheckBox {
                id: rememberPermission
                text: qsTr("Remember for this site")
                visible: !win.privateWindow && win.permissionRequest !== null
                    && workspace.canRememberSitePermission(win.permissionRequest.permissionType)
            }
        }
        footer: RowLayout {
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Block")
                onClicked: {
                    win.finishSitePermission(false, rememberPermission.checked)
                    permissionDialog.close()
                }
            }
            Button {
                text: qsTr("Allow")
                onClicked: {
                    win.finishSitePermission(true, rememberPermission.checked)
                    permissionDialog.close()
                }
            }
        }
        onClosed: win.finishSitePermission(false, false)
    }

    Menu {
        id: tabOptionsMenu
        parent: Overlay.overlay
        popupType: Popup.Item
        property int targetTab: -1
        readonly property int targetIndex: win.tabIndex(targetTab)
        readonly property var tab: targetIndex < 0 ? null : tabs.get(targetIndex)
        readonly property bool canGroup: Boolean(tab) && !tab.pinned && !tab.workerOrigin && !tab.ownerChat
        MenuItem {
            objectName: "pinTabMenuAction"
            text: tabOptionsMenu.tab?.pinned ? qsTr("Unpin tab") : qsTr("Pin tab")
            enabled: Boolean(tabOptionsMenu.tab) && !tabOptionsMenu.tab.workerOrigin && !tabOptionsMenu.tab.ownerChat
            onTriggered: win.toggleTabPin(tabOptionsMenu.targetTab)
        }
        MenuItem {
            objectName: "muteTabMenuAction"
            text: win.tabPage(tabOptionsMenu.targetTab)?.muted ? qsTr("Unmute tab") : qsTr("Mute tab")
            enabled: Boolean(win.tabPage(tabOptionsMenu.targetTab))
            onTriggered: win.toggleTabMute(tabOptionsMenu.targetTab)
        }
        MenuItem {
            text: qsTr("Move tab left")
            enabled: win.canMoveTab(tabOptionsMenu.targetIndex, -1)
            onTriggered: win.moveTab(tabOptionsMenu.targetTab, -1)
        }
        MenuItem {
            text: qsTr("Move tab right")
            enabled: win.canMoveTab(tabOptionsMenu.targetIndex, 1)
            onTriggered: win.moveTab(tabOptionsMenu.targetTab, 1)
        }
        MenuItem {
            objectName: "newTabGroup"
            text: qsTr("New tab group…")
            enabled: tabOptionsMenu.canGroup
            onTriggered: tabGroupDialog.createFor(tabOptionsMenu.targetTab)
        }
        MenuItem {
            text: qsTr("Move to tab group…")
            enabled: tabOptionsMenu.canGroup && win.tabGroups.length > 0
            onTriggered: tabGroupDialog.moveTab(tabOptionsMenu.targetTab)
        }
        MenuItem {
            text: qsTr("Remove tab from group")
            enabled: tabOptionsMenu.tab?.groupId > 0
            onTriggered: win.changeTabGroup(tabOptionsMenu.targetTab, -1)
        }
        MenuItem {
            objectName: "moveTabToChat"
            text: tabOptionsMenu.tab?.ownerChat ? qsTr("Return page to tabs") : qsTr("Move tab to current chat")
            visible: !win.privateWindow
            enabled: tabOptionsMenu.tab?.ownerChat ? !companion.running : win.canMoveToChat(tabOptionsMenu.targetTab)
            onTriggered: {
                if (tabOptionsMenu.tab?.ownerChat)
                    win.returnToTabs(tabOptionsMenu.targetTab)
                else
                    win.moveToChat(tabOptionsMenu.targetTab)
            }
        }
        MenuItem {
            objectName: "splitTabMenuAction"
            text: win.splitVisible && win.splitTabId === tabOptionsMenu.targetTab
                ? qsTr("Close split view") : qsTr("Open in split view")
            enabled: (win.splitVisible && win.splitTabId === tabOptionsMenu.targetTab)
                || win.canSplitTab(tabOptionsMenu.targetTab)
            onTriggered: {
                if (win.splitVisible && win.splitTabId === tabOptionsMenu.targetTab)
                    win.splitTabId = -1
                else
                    win.splitWithTab(tabOptionsMenu.targetTab)
            }
        }
        MenuItem {
            objectName: "moveTabToNewWindowAction"
            text: qsTr("Move tab to new window")
            enabled: win.canMoveTabToNewWindow(tabOptionsMenu.targetTab)
            onTriggered: win.moveTabToNewWindow(tabOptionsMenu.targetTab)
        }
        MenuItem {
            text: qsTr("Close tab")
            enabled: tabOptionsMenu.targetIndex >= 0
            onTriggered: win.closeTab(tabOptionsMenu.targetIndex)
        }
    }

    Menu {
        id: groupOptionsMenu
        parent: Overlay.overlay
        popupType: Popup.Item
        property int targetGroup: -1
        MenuItem {
            text: qsTr("Edit tab group…")
            onTriggered: tabGroupDialog.edit(groupOptionsMenu.targetGroup)
        }
        MenuItem {
            text: qsTr("Ungroup tabs")
            onTriggered: win.ungroupTabs(groupOptionsMenu.targetGroup)
        }
    }

    TabGroupDialog {
        id: tabGroupDialog
        objectName: "tabGroupDialog"
        shell: win
    }

    header: ColumnLayout {
        spacing: 0
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        Rectangle {
            color: chatTabsStrip.dropTarget?.transfer ? Qt.tint(win.surface, Qt.alpha(theme.accent, 0.21)) : win.surface
            Layout.fillWidth: true
            implicitHeight: 49
            Rectangle {
                id: profileAccentStripe
                objectName: "profileAccentStripe"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 3
                visible: !win.privateWindow && typeof browserSettings !== "undefined" && Boolean(browserSettings) && Boolean(browserSettings.profileAccentColor)
                color: win.profileAccent
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 6
                ToolButton {
                    objectName: "toggleActivitySidebar"
                    visible: !win.privateWindow
                    text: "☰"
                    font.pixelSize: 17
                    implicitWidth: 34
                    Accessible.name: qsTr("Toggle sidebar")
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    onClicked: {
                        if (win.canDockSidebar)
                            win.showSidebar = !win.showSidebar
                        else
                            sideDrawer.open()
                    }
                }
                Label {
                    visible: win.width >= 880
                    text: "Waypoint"
                    color: win.profileAccent
                    font.bold: true
                    font.pixelSize: 15
                    Layout.rightMargin: 10
                }
                TabStrip {
                    id: regularTabsStrip
                    objectName: "tabStrip"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    shell: win
                    model: tabs
                    transferTarget: chatTabsStrip
                    splitTarget: splitButton
                }
                ToolButton {
                    id: tabOptions
                    objectName: "tabOptions"
                    text: "⋯"
                    Accessible.name: qsTr("Tab options")
                    enabled: win.browserVisible && win.activeTabId >= 0
                    onClicked: win.openTabOptions(win.activeTabId, tabOptions)
                }
                ToolButton {
                    id: splitButton
                    objectName: "splitButton"
                    text: qsTr("Split")
                    enabled: win.browserVisible && tabs.count > 1
                    highlighted: win.splitVisible || Boolean(regularTabsStrip.dropTarget?.split)
                    onClicked: win.toggleSplit()
                }
                ToolButton {
                    visible: meetings.captureActive
                    text: "● " + qsTr("Meeting")
                    onClicked: win.openMeetings()
                }
                ToolButton { text: "+"; Accessible.name: qsTr("New tab"); onClicked: win.openTab("", true, null) }
                ToolButton {
                    objectName: "taskHistoryButton"
                    visible: !win.privateWindow
                    text: delegatedRuns.active.length ? qsTr("Tasks (%1)").arg(delegatedRuns.active.length) : qsTr("Tasks")
                    highlighted: companion.running || delegatedRuns.active.length > 0
                    Accessible.name: qsTr("Open task history")
                    onClicked: win.openTaskHistory()
                }
                ToolButton {
                    objectName: "chatWorkspace"
                    text: qsTr("Chat")
                    Accessible.name: qsTr("Toggle chat workspace")
                    highlighted: win.chatLayout !== "side" && !win.libraryVisible
                    onClicked: win.toggleChatWorkspace()
                }
            }
        }

        Rectangle {
            id: chatTabsRow
            Layout.fillWidth: true
            implicitHeight: 43
            visible: !win.privateWindow && win.companionVisible && !win.libraryVisible &&
                (win.chatLayout !== "side" || (companion.chatId && win.firstTabFor(companion.chatId) >= 0))
            color: regularTabsStrip.dropTarget?.transfer ? Qt.tint(win.surface, Qt.alpha(theme.accent, 0.21)) : win.surface
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 6
                Label { text: qsTr("Chat pages"); color: theme.accent }
                TabStrip {
                    id: chatTabsStrip
                    objectName: "chatPageStrip"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    shell: win
                    model: tabs
                    chatRow: true
                    ownerChat: companion.chatId
                    transferTarget: regularTabsStrip
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !companion.chatId || win.firstTabFor(companion.chatId) < 0
                        text: qsTr("Drop a tab here or add a page")
                        color: Qt.alpha(theme.foreground, 0.7)
                    }
                }
                ToolButton {
                    text: qsTr("Add page")
                    enabled: !companion.running && tabs.count < 30
                    onClicked: win.addChatPage()
                }
                ToolButton {
                    text: win.chatLayout === "pages" || win.chatLayout === "wide" ? qsTr("Hide pages") : qsTr("Show pages")
                    enabled: Boolean(companion.chatId) && win.firstTabFor(companion.chatId) >= 0
                    onClicked: win.toggleChatPages()
                }
                ToolButton {
                    visible: win.chatLayout === "pages" || win.chatLayout === "wide"
                    text: "↔"
                    Accessible.name: win.chatLayout === "wide" ? qsTr("Show companion beside pages") : qsTr("Widen chat pages")
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    onClicked: win.toggleWidePages()
                }
            }
        }
    }

    Drawer {
        id: sideDrawer
        objectName: "activityDrawer"
        parent: Overlay.overlay
        width: 252
        height: parent.height
        interactive: !win.privateWindow && !win.canDockSidebar
        dragMargin: 0
        contentItem: ActivitySidebar {
            shell: win
            tabs: win.tabModel
            agent: companion
            onPicked: sideDrawer.close()
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        ActivitySidebar {
            objectName: "dockedSidebar"
            shell: win
            tabs: win.tabModel
            agent: companion
            visible: win.sidebarDocked
            Layout.preferredWidth: 226
            Layout.fillHeight: true
        }
        ColumnLayout {
            id: browserColumn
            Layout.minimumWidth: 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: win.browserVisible
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                id: navigation
                readonly property bool compact: browserColumn.width < 710
                Layout.margins: 7
                Layout.minimumWidth: 0
                spacing: compact ? 1 : 4
                ToolButton { implicitWidth: 30; text: "‹"; Accessible.name: qsTr("Back"); enabled: win.page?.canGoBack ?? false; onClicked: win.page.goBack() }
                ToolButton { implicitWidth: 30; text: "›"; Accessible.name: qsTr("Forward"); enabled: win.page?.canGoForward ?? false; onClicked: win.page.goForward() }
                ToolButton {
                    implicitWidth: 30
                    text: win.page?.loading ? "×" : "↻"
                    Accessible.name: win.page?.loading ? qsTr("Stop loading") : qsTr("Reload")
                    enabled: win.page !== null
                    onClicked: win.page.loading ? win.page.stop() : win.page.reload()
                }
                TextField {
                    id: addressField
                    objectName: "addressField"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 94
                    leftPadding: 12
                    rightPadding: 12
                    background: Rectangle {
                        radius: 11
                        implicitHeight: 40
                        color: win.surface
                        border.color: addressField.activeFocus ? win.profileAccent : win.edge
                    }
                    selectByMouse: true
                    Accessible.name: qsTr("Search or enter an address")
                    placeholderText: ""
                    topPadding: 8
                    bottomPadding: 8
                    verticalAlignment: TextInput.AlignVCenter
                    text: win.page ? String(win.page.url) : ""
                    Label {
                        anchors.fill: parent
                        anchors.leftMargin: addressField.leftPadding
                        anchors.rightMargin: addressField.rightPadding
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        text: addressField.Accessible.name
                        font: addressField.font
                        color: Qt.alpha(theme.foreground, 0.52)
                        visible: addressField.text.length === 0
                    }
                    Component.onCompleted: {
                        if (!activeFocus)
                            cursorPosition = 0
                    }
                    onTextChanged: {
                        if (!activeFocus)
                            cursorPosition = 0
                    }
                    onAccepted: win.navigate(text)
                    Connections {
                        target: win
                        function onPageChanged() { addressField.text = win.page ? String(win.page.url) : "" }
                    }
                    Connections {
                        target: win.page
                        function onUrlChanged() { addressField.text = String(win.page.url) }
                    }
                }
                ToolButton {
                    objectName: "stopMediaCaptureButton"
                    visible: Boolean(win.page && win.page.capturingMedia)
                    highlighted: true
                    text: win.mediaCaptureBannerText(win.page)
                    Accessible.name: qsTr("Stop active media capture")
                    onClicked: {
                        if (win.page) {
                            win.page.stopMediaCapture()
                            win.browserStatus = qsTr("Stopped media capture and reloaded the tab.")
                        }
                    }
                }
                ToolButton {
                    implicitWidth: 32
                    text: {
                        void workspace.bookmarks
                        return win.page && workspace.isBookmarked(win.page.url) ? "★" : "☆"
                    }
                    Accessible.name: qsTr("Toggle bookmark")
                    enabled: win.page !== null && !win.privateWindow
                    onClicked: workspace.toggleBookmark(win.page.url, win.page.title)
                }
                ToolButton {
                    text: navigation.compact ? "☷" : qsTr("Library")
                    implicitWidth: navigation.compact ? 32 : 70
                    Accessible.name: qsTr("Library")
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    onClicked: win.libraryVisible = !win.libraryVisible
                }
                ToolButton {
                    objectName: "openSettingsButton"
                    text: navigation.compact ? "⚙" : qsTr("Settings")
                    implicitWidth: navigation.compact ? 32 : 76
                    Accessible.name: qsTr("Settings")
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    onClicked: win.openSettings("")
                }
                ToolButton {
                    text: navigation.compact ? "◫" : qsTr("Companion")
                    implicitWidth: navigation.compact ? 32 : 107
                    Accessible.name: qsTr("Companion")
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    highlighted: win.companionVisible
                    onClicked: win.toggleCompanion()
                }
            }

            RowLayout {
                visible: !win.privateWindow && !win.libraryVisible && meetings.state === "idle" &&
                    Boolean(win.page && workspace.isMeetingPage(win.page.url))
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Meeting page")
                    elide: Text.ElideRight
                }
                Button {
                    text: qsTr("Set up recording")
                    onClicked: {
                        win.openMeetings()
                        meetingsPane.openRecorder()
                    }
                }
            }

            FindBar {
                id: findBar
                page: win.page
                Layout.fillWidth: true
                Layout.margins: 7
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                Item {
                    id: pageArea
                    anchors.fill: parent
                    visible: !win.libraryVisible
                    Repeater {
                        id: tabViews
                        onItemAdded: win.viewEpoch++
                        onItemRemoved: win.viewEpoch++
                        model: tabs
                        delegate: Loader {
                            id: tabLoader
                            required property int tabId
                            required property string initialUrl
                            required property bool initialized
                            required property string workerOrigin
                            required property bool workerUsesSignIns
                            active: initialized
                            readonly property bool secondary: win.splitVisible && tabId === win.splitTabId
                            visible: tabId === win.activeTabId || secondary
                            x: secondary ? Math.floor(pageArea.width / 2) + 1 : 0
                            width: win.splitVisible ? (secondary ? pageArea.width - x : Math.floor(pageArea.width / 2))
                                : pageArea.width
                            height: pageArea.height
                            sourceComponent: BrowserTab {
                                url: tabLoader.initialUrl
                                profile: tabLoader.workerOrigin && !tabLoader.workerUsesSignIns ? workerProfile : regularProfile
                                scopeUrl: tabLoader.workerOrigin
                                desiredLifecycle: {
                                    void win.lifecycleRevision
                                    if (tabLoader.tabId === win.activeTabId || tabLoader.secondary || tabLoader.workerOrigin)
                                        return "active"
                                    return typeof tabLifecycle !== "undefined" && tabLifecycle
                                        ? tabLifecycle.tabState(tabLoader.tabId) : "active"
                                }
                                onTitleChanged: {
                                    const index = win.tabIndex(tabLoader.tabId)
                                    if (index >= 0)
                                        tabs.setProperty(index, "heading", tabLoader.workerOrigin ? "↳ " + title : title)
                                }
                                onUrlChanged: if (!tabLoader.workerOrigin) win.scheduleSessionSave()
                                onVisited: function(address, heading) {
                                    if (!tabLoader.workerOrigin) {
                                        if (!win.privateWindow)
                                            workspace.visit(address, heading)
                                        win.scheduleSessionSave()
                                    }
                                }
                                onNewTabRequested: function(request) {
                                    const owner = tabs.get(win.tabIndex(tabLoader.tabId))?.ownerChat || ""
                                    win.openTab("", !owner || owner === companion.chatId, request, "", false, false, null, owner)
                                }
                                onSitePermissionRequested: function(permission) { win.requestSitePermission(permission, tabLoader.tabId) }
                                onJsDialogRequested: function(request) { win.handleJsDialog(request) }
                            }
                        }
                    }
                }

                Loader {
                    id: dashboardLoader
                    active: win.sessionReady && win.browserVisible && !win.libraryVisible && !win.page && !win.privateWindow
                    width: win.splitVisible ? Math.floor(parent.width / 2) : parent.width
                    height: parent.height
                    sourceComponent: WorkspaceDashboard {
                        agent: companion
                        shell: win
                        recorder: meetings
                        store: workspace
                    }
                }

                ColumnLayout {
                    anchors.verticalCenter: parent.verticalCenter
                    x: (width < parent.width - 44 ? (win.splitVisible ? parent.width / 2 : parent.width) / 2 - width / 2 : 22)
                    width: Math.min((win.splitVisible ? parent.width / 2 : parent.width) - 44, 460)
                    visible: win.privateWindow && !win.page && !win.libraryVisible
                    spacing: 12
                    Label { text: "Waypoint"; color: theme.accent; font.pixelSize: 43; font.weight: Font.DemiBold }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Browse, research and work with your companion.")
                        color: theme.foreground
                        wrapMode: Text.WordWrap
                        font.pixelSize: 16
                    }
                    TextField {
                        Layout.fillWidth: true
                        placeholderText: qsTr("Search the web")
                        onAccepted: win.navigate(text)
                    }
                    Button { text: qsTr("Open library"); onClicked: win.libraryVisible = true }
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: browserColumn.width < 500 ? 10 : 24
                    visible: win.libraryVisible
                    spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        ComboBox {
                            id: librarySection
                            objectName: "librarySection"
                            Layout.minimumWidth: 150
                            implicitContentWidthPolicy: ComboBox.WidestText
                            model: [
                                { label: qsTr("Bookmarks"), key: "bookmarks" },
                                { label: qsTr("History"), key: "history" },
                                { label: qsTr("Reports"), key: "reports" },
                                { label: qsTr("Skills"), key: "workflows" },
                                { label: qsTr("Task history"), key: "runs" },
                                { label: qsTr("Routines"), key: "routines" },
                                { label: qsTr("Meetings"), key: "meetings" },
                                { label: qsTr("Downloads"), key: "downloads" },
                                { label: qsTr("Projects"), key: "projects" },
                                { label: qsTr("MCP"), key: "mcp" },
                                { label: qsTr("Extensions"), key: "extensions" },
                                { label: qsTr("Settings"), key: "settings" },
                                { label: qsTr("Privacy"), key: "privacy" },
                                { label: qsTr("Help"), key: "help" }
                            ].filter(entry => !win.privateWindow || entry.key !== "workflows").concat(win.privateWindow ? [] : [
                                { label: qsTr("Chats"), key: "chats" },
                                { label: qsTr("Site permissions"), key: "permissions" },
                                { label: qsTr("Memory"), key: "memory" },
                                { label: qsTr("Team memory"), key: "team-memory" },
                                { label: qsTr("Token usage"), key: "usage" }
                            ])
                            textRole: "label"
                            valueRole: "key"
                            onActivated: {
                                win.libraryMode = currentValue
                                win.selectedReport = null
                                downloadsPane.settingsMode = false
                                libraryFilter.clear()
                                if (currentValue === "memory")
                                    memoryPane.open()
                                if (currentValue === "workflows")
                                    skillsPane.reset()
                                if (currentValue === "usage")
                                    usagePane.showFor("")
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            visible: win.libraryMode === "downloads"
                            text: downloadsPane.settingsMode ? qsTr("View downloads") : qsTr("Download settings")
                            onClicked: downloadsPane.settingsMode = !downloadsPane.settingsMode
                        }
                    }
                    RoutinesPane {
                        id: routinesPane
                        shell: win
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        privateWindow: win.privateWindow
                        visible: win.libraryMode === "routines"
                    }
                    MeetingsPane {
                        id: meetingsPane
                        objectName: "meetingsPane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        shell: win
                        visible: win.libraryMode === "meetings"
                    }
                    ChatsPane {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        shell: win
                        agent: companion
                        visible: win.libraryMode === "chats"
                    }
                    MemoryPane {
                        id: memoryPane
                        objectName: "memoryPane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !win.privateWindow && win.libraryMode === "memory"
                        scopes: win.knowledgeScopes
                        shell: win
                    }
                    TeamMemoryPane {
                        id: teamMemoryPane
                        objectName: "teamMemoryPane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !win.privateWindow && win.libraryMode === "team-memory"
                        shell: win
                    }
                    SkillsPane {
                        id: skillsPane
                        objectName: "skillsPane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !win.privateWindow && win.libraryMode === "workflows"
                        scopes: win.knowledgeScopes
                        shell: win
                    }
                    UsagePane {
                        id: usagePane
                        objectName: "tokenUsagePane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !win.privateWindow && win.libraryMode === "usage"
                        shell: win
                    }
                    DownloadsPane {
                        id: downloadsPane
                        objectName: "downloadsPane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: win.libraryMode === "downloads"
                        privateWindow: win.privateWindow
                        onStatusChanged: function(message) { win.browserStatus = message }
                    }
                    SettingsPane {
                        id: settingsPane
                        objectName: "settingsPane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: win.libraryMode === "settings"
                        privateWindow: win.privateWindow
                        shell: win
                        onImportRequested: function(bookmarks, history) {
                            workspace.importBookmarks(bookmarks)
                            workspace.importHistory(history)
                        }
                        onNavigateRequested: function(route) { win.navigate(route) }
                        onStatusChanged: function(message) { win.browserStatus = message }
                    }
                    PrivacyPane {
                        id: privacyPane
                        objectName: "privacyPane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: win.libraryMode === "privacy"
                        privateWindow: win.privateWindow
                        profileDir: win.privateWindow ? "" : (typeof profileDirectory !== "undefined" ? profileDirectory : "")
                        onClearRequested: function(options) {
                            if (typeof siteDataManager !== "undefined" && siteDataManager) {
                                siteDataManager.clearWebEngineData(
                                    regularProfile,
                                    Boolean(options.httpCache),
                                    Boolean(options.cookies),
                                    Boolean(options.visitedLinks))
                            }
                            if (options.history && !win.privateWindow)
                                workspace.clearHistory()
                            if (options.sitePermissions && !win.privateWindow)
                                workspace.clearSitePermissions()
                            if (options.downloadHistory && !win.privateWindow)
                                workspace.clearDownloadHistory()
                        }
                        onLocalResetCompleted: function(result) {
                            if (!result || !result.ok)
                                return
                            const scopes = result.resetScopes || []
                            const removed = result.removedPaths || []
                            if (scopes.indexOf("chats") >= 0)
                                companion.clearActiveChatAfterReset()
                            if (scopes.indexOf("reports") >= 0 || scopes.indexOf("workspace") >= 0)
                                win.selectedReport = null
                            if ((scopes.indexOf("cache") >= 0 || removed.indexOf("cache") >= 0
                                        || privacyPane.selectedResetScopes().cache)
                                    && typeof siteDataManager !== "undefined" && siteDataManager) {
                                siteDataManager.clearWebEngineData(regularProfile, true, false, false)
                            }
                        }
                        onStatusChanged: function(message) { win.browserStatus = message }
                    }
                    McpSettingsPane {
                        id: mcpPane
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: win.libraryMode === "mcp"
                        privateWindow: win.privateWindow
                        shell: win
                    }
                    ProjectsPane {
                        id: projectsPane
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: win.libraryMode === "projects"
                        privateWindow: win.privateWindow
                        shell: win
                    }
                    ExtensionsPane {
                        id: extensionsPane
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: win.libraryMode === "extensions"
                        privateWindow: win.privateWindow
                        shell: win
                    }
                    ScrollView {
                        id: helpPane
                        objectName: "helpPane"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: win.libraryMode === "help"
                        contentWidth: availableWidth
                        clip: true
                        ColumnLayout {
                            width: helpPane.availableWidth
                            spacing: 16
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Waypoint Quick Start & Shortcuts")
                                font.pixelSize: 18
                                font.weight: Font.DemiBold
                                wrapMode: Text.WordWrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Everything below works offline inside Waypoint.")
                                color: Qt.alpha(theme.foreground, 0.72)
                                wrapMode: Text.WordWrap
                            }
                            GroupBox {
                                Layout.fillWidth: true
                                title: qsTr("Quick start")
                                ColumnLayout {
                                    width: parent.width
                                    spacing: 8
                                    Label {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: qsTr("Use the address bar to enter a URL, search the web, or open built-in pages such as waypoint://settings, waypoint://downloads, and waypoint://help.")
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: qsTr("Use the sidebar to switch between tabs, recent chats, routines, skills, and meetings, or click ⋯ at the bottom of the sidebar to show or hide shortcuts.")
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: qsTr("Private windows keep browsing history, bookmarks, saved reports, and task history isolated from your regular profile.")
                                    }
                                }
                            }
                            GroupBox {
                                Layout.fillWidth: true
                                title: qsTr("Keyboard shortcuts")
                                ColumnLayout {
                                    width: parent.width
                                    spacing: 6
                                    Repeater {
                                        model: typeof browserSettings !== "undefined" && browserSettings ? browserSettings.shortcutEntries() : []
                                        delegate: RowLayout {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.label || modelData.id
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                text: modelData.sequence || ""
                                                font.family: "monospace"
                                                color: Qt.alpha(theme.foreground, 0.78)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !win.privateWindow && win.libraryMode === "permissions" && workspace.sitePermissions.length === 0
                        text: qsTr("No saved site permissions.")
                    }
                    ListView {
                        id: sitePermissionsList
                        objectName: "sitePermissionsList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !win.privateWindow && win.libraryMode === "permissions"
                        clip: true
                        model: win.privateWindow ? [] : workspace.sitePermissions
                        delegate: RowLayout {
                            required property var modelData
                            width: sitePermissionsList.width
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("%1 · %2").arg(modelData.origin).arg(win.sitePermissionLabel(modelData.type))
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                            }
                            Label { text: modelData.decision === "allow" ? qsTr("Allowed") : qsTr("Blocked") }
                            Button {
                                objectName: "resetSitePermission"
                                text: qsTr("Ask again")
                                onClicked: {
                                    if (!workspace.setSitePermission(modelData.origin, modelData.type, ""))
                                        win.browserStatus = qsTr("Could not save the site permission.")
                                }
                            }
                        }
                    }
                    TextField {
                        id: libraryFilter
                        objectName: "libraryFilter"
                        visible: !win.selectedReport &&
                            !["routines", "meetings", "chats", "downloads", "permissions", "workflows", "memory", "usage", "settings", "privacy", "help"].includes(win.libraryMode)
                        Layout.fillWidth: true
                        placeholderText: qsTr("Filter library")
                    }
                    ListView {
                        id: libraryList
                        objectName: "libraryList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: libraryFilter.visible
                        clip: true
                        model: win.matchesLibrary(win.libraryMode === "bookmarks" ? workspace.bookmarks
                            : win.libraryMode === "history" ? workspace.history
                            : win.libraryMode === "runs" ? delegatedRuns.historyRows : workspace.reports,
                            libraryFilter.text, win.libraryMode === "reports")
                        delegate: ItemDelegate {
                            required property var modelData
                            objectName: modelData.runKey ? "activeTaskRow" : modelData.planId ? "savedPlanRow" : "libraryRow"
                            width: libraryList.width
                            text: modelData.needsInput ? qsTr("Needs input · %1").arg(modelData.title)
                                : modelData.phase === "approval" ? qsTr("Needs review · %1").arg(modelData.title)
                                : modelData.runKey ? qsTr("Active plan · %1").arg(modelData.title)
                                : modelData.planId ? qsTr("Saved plan · %1").arg(modelData.title) : modelData.title
                            onClicked: {
                                if (modelData.url)
                                    win.openTab(modelData.url, true, null)
                                else if (win.libraryMode === "runs")
                                    win.selectedReport = modelData
                                else if (modelData.goal) {
                                    win.companionVisible = true
                                    if (companion.loadWorkflow(modelData))
                                        win.libraryVisible = false
                                } else
                                    win.selectedReport = modelData
                            }
                        }
                        Label { anchors.centerIn: parent; visible: libraryList.count === 0; text: qsTr("Nothing saved here yet.") }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: win.libraryMode === "reports" && Boolean(win.selectedReport)
                        text: win.selectedReport?.title || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: 20
                        font.weight: Font.DemiBold
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: Boolean(win.selectedReport)
                        TextArea {
                            readOnly: true
                            selectByMouse: true
                            textFormat: TextEdit.PlainText
                            text: !win.selectedReport ? "" : (win.selectedReport.goal ? win.selectedReport.goal + "\n\n" : "")
                                + win.selectedReport.body
                            wrapMode: TextEdit.Wrap
                        }
                    }
                    WorkerRequests {
                        objectName: "taskWorkerRequests"
                        Layout.fillWidth: true
                        shell: win
                        run: delegatedRuns.forKey(win.selectedReport?.runKey)
                    }
                    ResultTableCard {
                        objectName: "libraryResultTable"
                        Layout.fillWidth: true
                        shell: win
                        persistable: !win.privateWindow && win.libraryMode === "reports" && Boolean(win.selectedReport?.date)
                        table: win.selectedReport?.table || null
                        onExportStatus: message => win.browserStatus = message
                        onOpenUrls: urls => win.browserStatus = win.openComparisonTabs(urls, "").message
                        onTableEdited: updatedTable => {
                            if (!win.selectedReport)
                                return
                            win.selectedReport = Object.assign({}, win.selectedReport, { table: updatedTable })
                            if (!win.privateWindow && win.libraryMode === "reports" && win.selectedReport.date)
                                workspace.updateReportTable(win.selectedReport.title, win.selectedReport.date, updatedTable)
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 6
                        visible: Boolean(win.selectedReport)
                        Button {
                            text: win.selectedReport?.planId || win.selectedReport?.runKey ? qsTr("Copy plan") : qsTr("Copy report")
                            onClicked: workspace.copy((win.selectedReport.goal ? win.selectedReport.goal + "\n\n" : "")
                                + win.selectedReport.body + workspace.tableText(win.selectedReport.table || {}))
                        }
                        Button {
                            objectName: "continueReportChat"
                            visible: !win.privateWindow && Boolean(win.selectedReport?.chatId)
                                && !win.selectedReport?.planId && !win.selectedReport?.runKey
                            enabled: companion.canSwitchChat
                            text: qsTr("Continue chat")
                            onClicked: win.openReportChat()
                        }
                        Button {
                            visible: win.libraryMode === "runs" && !win.selectedReport?.planId && !win.selectedReport?.runKey
                            text: qsTr("Review and rerun")
                            onClicked: {
                                win.companionVisible = true
                                if (companion.loadWorkflow(win.selectedReport))
                                    win.libraryVisible = false
                            }
                        }
                        Button {
                            objectName: "reviewPlanFromHistory"
                            visible: Boolean(win.selectedReport?.planId || win.selectedReport?.runKey)
                            enabled: companion.canSwitchChat && companion.sourcesReady
                                && (Boolean(win.selectedReport?.runKey) || !delegatedRuns.forChat(win.selectedReport?.chatId))
                            text: win.selectedReport?.runKey ? qsTr("Open run") : qsTr("Review saved plan")
                            onClicked: win.openSavedPlan()
                        }
                        Button {
                            objectName: "pauseRunFromHistory"
                            visible: Boolean(win.selectedReport?.runKey)
                            text: qsTr("Pause run")
                            onClicked: delegatedRuns.pause(delegatedRuns.forKey(win.selectedReport?.runKey))
                        }
                        Button {
                            objectName: "exportSavedPlan"
                            visible: Boolean(win.selectedReport?.planId)
                            text: qsTr("Export plan")
                            onClicked: win.exportSelectedReport(false)
                        }
                        Button {
                            visible: Boolean(win.selectedReport?.planId) && !win.selectedReport?.runKey
                            text: qsTr("Discard saved plan")
                            onClicked: {
                                workspace.forgetDelegations(win.selectedReport.planId)
                                win.selectedReport = null
                            }
                        }
                        Button {
                            visible: win.libraryMode === "reports"
                            text: qsTr("Export")
                            onClicked: reportFormats.open()
                            Menu {
                                id: reportFormats
                                MenuItem { text: qsTr("Markdown"); onTriggered: win.exportSelectedReport(false) }
                                MenuItem { text: qsTr("PDF"); onTriggered: win.exportSelectedReport(true) }
                                MenuItem { objectName: "exportReportHtml"; text: qsTr("HTML"); onTriggered: win.exportSelectedReportHtml(false) }
                                MenuItem { objectName: "exportReportSlides"; text: qsTr("Slides (HTML)"); onTriggered: win.exportSelectedReportHtml(true) }
                            }
                        }
                        Button { text: qsTr("Back to library"); onClicked: win.selectedReport = null }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                visible: text !== ""
                text: win.page?.failure || win.browserStatus
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }
            Button {
                visible: downloadsPane.active.length > 0 && !(win.libraryVisible && win.libraryMode === "downloads")
                Layout.leftMargin: 12
                text: qsTr("View downloads")
                onClicked: win.openDownloads(false)
            }
        }

        AgentPane {
            id: companion
            objectName: "companion"
            shell: win
            delegations: delegatedRuns
            visible: win.companionVisible && (win.chatLayout !== "wide" || win.libraryVisible)
            Layout.fillWidth: !win.browserVisible
            Layout.fillHeight: true
            Layout.minimumWidth: win.browserVisible ? 330 : 0
            Layout.preferredWidth: Math.min(420, (win.width - (win.sidebarDocked ? 226 : 0)) * 0.46)
            onChatIdChanged: {
                if (win.activeOwner && win.activeOwner !== chatId)
                    win.chatLayout = "full"
            }
        }
    }

    Connections {
        target: typeof tabLifecycle !== "undefined" ? tabLifecycle : null
        function onChanged() { win.lifecycleRevision++ }
    }

    onActiveTabIdChanged: {
        scheduleSessionSave()
        if (typeof tabLifecycle !== "undefined" && tabLifecycle && activeTabId >= 0)
            tabLifecycle.touchTab(activeTabId)
    }

    Timer {
        interval: 60000
        repeat: true
        running: true
        onTriggered: win.evaluateIdleTabs()
    }

    Dialog {
        id: jsDialog
        objectName: "jsDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(440, win.width - 40)
        title: {
            if (!win.pendingJsDialog)
                return qsTr("Page dialog")
            if (win.pendingJsDialog.type === JavaScriptDialogRequest.DialogTypeUnload)
                return qsTr("Leave page?")
            if (win.pendingJsDialog.type === JavaScriptDialogRequest.DialogTypeConfirm)
                return qsTr("Confirm action")
            if (win.pendingJsDialog.type === JavaScriptDialogRequest.DialogTypePrompt)
                return qsTr("Page prompt")
            return qsTr("Page message")
        }
        onRejected: {
            if (win.pendingJsDialog) {
                const req = win.pendingJsDialog
                win.pendingJsDialog = null
                req.dialogReject()
            }
        }
        ColumnLayout {
            width: parent.width
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: win.pendingJsDialog?.message || (win.pendingJsDialog?.type === JavaScriptDialogRequest.DialogTypeUnload
                    ? qsTr("Changes you made on this page may not be saved.") : "")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            TextField {
                id: jsDialogPromptField
                Layout.fillWidth: true
                visible: win.pendingJsDialog?.type === JavaScriptDialogRequest.DialogTypePrompt
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    visible: win.pendingJsDialog?.type !== JavaScriptDialogRequest.DialogTypeAlert
                    text: win.pendingJsDialog?.type === JavaScriptDialogRequest.DialogTypeUnload
                        ? qsTr("Stay") : qsTr("Cancel")
                    onClicked: jsDialog.reject()
                }
                Button {
                    highlighted: true
                    text: win.pendingJsDialog?.type === JavaScriptDialogRequest.DialogTypeUnload
                        ? qsTr("Leave") : qsTr("OK")
                    onClicked: {
                        if (win.pendingJsDialog) {
                            const req = win.pendingJsDialog
                            win.pendingJsDialog = null
                            if (req.type === JavaScriptDialogRequest.DialogTypePrompt)
                                req.dialogAccept(jsDialogPromptField.text)
                            else
                                req.dialogAccept()
                        }
                        jsDialog.close()
                    }
                }
            }
        }
    }

    ProviderOnboardingDialog {
        id: providerOnboardingDialog
        parent: Overlay.overlay
        shell: win
        privateWindow: win.privateWindow
        onSetupSkipped: {
            win.companionVisible = false
            addressField.forceActiveFocus()
        }
        onProviderSelected: function(providerId, initialSetup) {
            if (win.page || win.libraryVisible || companion.chatId || companion.draftText || companion.running)
                win.companionVisible = true
            const info = typeof agentProviders !== "undefined" && agentProviders
                ? agentProviders.providerDetails(providerId) : null
            win.browserStatus = qsTr("Active AI provider set to %1.").arg(info?.name || providerId)
            if (initialSetup && !win.privateWindow && typeof profileOnboarding !== "undefined" && profileOnboarding
                && !workspace.memory("") && !companion.draftText && !companion.chatId) {
                win.openProfileOnboarding(true)
            }
        }
    }

    ProfileOnboardingDialog {
        id: profileOnboardingDialog
        parent: Overlay.overlay
        shell: win
        privateWindow: win.privateWindow
        onProfileSaved: {
            win.browserStatus = qsTr("Starter profile saved to Memory.")
        }
    }
}
