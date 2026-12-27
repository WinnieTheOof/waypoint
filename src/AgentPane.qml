import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: pane
    required property var shell
    required property var delegations
    color: shell.surface
    border.color: shell.edge

    property bool dashboardExpanded: false
    property alias draftText: prompt.text
    function focusDraft() {
        prompt.forceActiveFocus()
        prompt.cursorPosition = prompt.length
    }
    readonly property bool captureActive: !shell.privateWindow && meetings.captureActive
    onCaptureActiveChanged: {
        if (captureActive)
            dashboardExpanded = true
    }

    property string phase: "idle"
    property int generation: 0
    property int taskTab: -1
    property int pageRevision: -1
    property int loadChecks: 0
    property string runInstructions: ""
    property bool runUsesMemory: false
    property string runMemoryOwner: ""
    property string runMemory: ""
    property string goal: ""
    property string mode: "operate"
    property string requestMode: "auto"
    property var runPermissions: ({})
    property var approvedSites: []
    readonly property bool operating: running && mode === "operate"
    readonly property bool automaticSteps: operating && Object.keys(runPermissions)
        .some(key => key !== "worker_link" && runPermissions[key] === "allow")
    property string status: ""
    property string workflowMode: ""
    property string suggestedUrl: ""
    property string suggestedFind: ""
    property string resultText: ""
    property var trace: []
    property bool traceHasReply: false
    onTraceChanged: traceHasReply = false
    property var attachedPages: []
    readonly property bool hasWorkspaceContext: attachedPages.some(entry => entry.tabId === "workspace:context")
    property var sourceTabs: []
    property string sourceMessage: ""
    property bool mentionFeedback: false
    property int sourceGeneration: 0
    property int sourceTab: -1
    property var conversation: []
    property bool expandedReplies: false
    readonly property bool hasLongReplies: conversation.some(turn => turn.role === "assistant" && turn.text.length > 1800)
    readonly property var displayedTurns: conversation.map(turn =>
        (turn.role === "user" ? qsTr("You") : qsTr("Companion")) + "\n"
            + (turn.role === "assistant" && !expandedReplies ? shortReply(turn.text) : turn.text))

    // Use verbatim excerpts and retain links from the omitted middle. The
    // conversation, clipboard, saved reports and requests still use full text.
    function shortReply(text) {
        if (text.length <= 1800)
            return text
        let start = text.lastIndexOf("\n", 480)
        if (start < 220)
            start = Math.max(360, text.lastIndexOf(" ", 480))
        let end = text.indexOf("\n", text.length - 680)
        if (end < 0 || end > text.length - 380)
            end = text.length - 600
        const head = text.slice(0, start).trim()
        const tail = text.slice(end).trim()
        const links = (text.match(/https?:\/\/[^\s<>\x22\x27]+/gi) || [])
            .filter(link => !head.includes(link) && !tail.includes(link))
        return [head, "…", tail].concat(Array.from(new Set(links))).join("\n\n")
    }

    function saveReadingPosition() {
        if (shell.privateWindow || !chatId || running || !hasLongReplies || followups.length)
            return
        chatHistory.saveReadingPosition(chatId, expandedReplies, transcriptScroll.fraction(), conversation.length)
    }
    property bool earlierTableExpanded: false
    readonly property var replyTable: conversation[conversation.length - 1]?.table || {}
    readonly property bool latestTurnHasTable: Boolean(replyTable?.rows?.length)
    readonly property var conversationTableEntries: {
        const entries = []
        for (let i = conversation.length - 1; i >= 0; --i) {
            if (conversation[i]?.table)
                entries.push({ turnIndex: i, table: conversation[i].table })
        }
        return entries
    }
    readonly property var conversationTables: conversationTableEntries.map(entry => entry.table)
    readonly property bool tableCardVisible: !running && conversationTables.length > 0
        && (latestTurnHasTable || earlierTableExpanded)
    property string chatId: ""
    property string chatTitle: ""
    property bool loadingChat: false
    property var runSources: []
    property var visiblePagesToRead: []
    property var followups: []
    property var heldFollowups: ({})
    property bool sendingFollowups: false
    property var nextAction: null
    readonly property string pendingOrigin: nextAction?.address ? workspace.browserOrigin(nextAction.address) : ""
    readonly property bool approvingSite: Boolean(pendingOrigin) && !approvedSites.includes(pendingOrigin)
    property var snapshot: null
    property int modelPrefsRevision: 0
    property int companionExtrasRevision: 0
    property var pendingCrossProviderRequest: null
    property string pendingChatProvider: ""
    property string runProvider: "codex"
    property int scratchpadRevision: 0
    property var pendingUserPrompt: null
    property var pendingAgentMcpCall: null
    property var operateFeedback: []
    property bool collectedItemsExpanded: true
    property string lastFailedGoal: ""
    property string lastFailedMode: ""
    property string companionExtrasNotice: ""
    readonly property var companionProfile: {
        void pane.companionExtrasRevision
        return !shell.privateWindow && typeof companionExtras !== "undefined" && companionExtras && workspace.selectedCompanion
            ? companionExtras.profile(workspace.selectedCompanion)
            : ({ name: "", badge: "", color: "", files: [] })
    }
    readonly property bool running: phase !== "idle"
    readonly property bool ready: !running && !backend.busy && !researchGroup.busy
    readonly property bool activeProgressVisible: running
        && phase !== "approval"
        && phase !== "waiting_user"
        && phase !== "delegated"
    readonly property string activeProgressStage: {
        if (!activeProgressVisible)
            return ""
        if (phase === "context")
            return qsTr("Reading visible pages…")
        if (phase === "reading")
            return qsTr("Inspecting the page…")
        if (phase === "research")
            return qsTr("Researching primary & independent sources…")
        if (phase === "acting")
            return status || qsTr("Running step…")
        if (phase === "thinking") {
            if (mode === "auto")
                return qsTr("Choosing workflow…")
            if (mode === "research")
                return qsTr("Synthesizing comparison…")
            if (mode === "operate")
                return qsTr("Planning next browser step…")
            return qsTr("Working with %1…").arg(providerShortName(runProvider || activeProviderId()))
        }
        return status
    }
    readonly property string activeProgressDetail: {
        if (!activeProgressVisible)
            return ""
        if (phase === "research") {
            const activity = researchGroup.activity || ""
            if (activity)
                return activity
            return status !== activeProgressStage ? status : ""
        }
        if (phase === "thinking") {
            const activity = backend.activity || ""
            if (activity)
                return activity
            return status !== activeProgressStage ? status : ""
        }
        return ""
    }
    readonly property int activeElapsedSeconds: {
        if (!activeProgressVisible)
            return 0
        if (phase === "research")
            return researchGroup.elapsedSeconds || 0
        if (phase === "thinking")
            return backend.elapsedSeconds || 0
        return 0
    }
    readonly property bool canSwitchChat: !running || (!shell.privateWindow && phase === "delegated")
    readonly property var browserTeam: delegations.forChat(chatId)
    readonly property var taskPermissions: phase === "delegated" ? browserTeam?.browserPermissions || runPermissions : runPermissions
    readonly property bool sourcesReady: sourceTab < 0 && !documentAttachments.busy
    readonly property int actionLimit: 30
    readonly property var collectedItems: {
        void pane.scratchpadRevision
        return typeof taskScratchpad !== "undefined" && taskScratchpad
            ? taskScratchpad.itemsForChat(pane.chatId || "active") : []
    }
    readonly property int collectedEventCount: {
        void pane.scratchpadRevision
        return typeof taskScratchpad !== "undefined" && taskScratchpad
            ? taskScratchpad.eventCount(pane.chatId || "active") : 0
    }
    readonly property string workflowGoal: prompt.text.trim() || goal
    readonly property bool memoryAvailable: Boolean(workspace.memories.profile ||
        (workspace.selectedCompanion && (workspace.memories.companions || {})[workspace.selectedCompanion]))
    readonly property var quickWorkflows: [
        {
            title: qsTr("Compare store deals"),
            mode: "operate",
            goal: qsTr("Browse this store (ask me to sign in first if needed), filter for the best laptop deals matching my specs, save each candidate with price and specs, and finish with a ranked comparison table.")
        },
        {
            title: qsTr("Sync deadlines to Calendar"),
            mode: "operate",
            goal: qsTr("Open my course calendar or Moodle page (pause for login if needed), collect all upcoming exams and assignment deadlines as calendar events with ISO dates and times, and prepare them for .ics export or Google Calendar.")
        },
        {
            title: qsTr("Compare open tabs"),
            mode: "ask",
            goal: qsTr("Compare the options across my open pages in a structured table with key specifications, pricing, trade-offs, and direct source links.")
        },
        {
            title: qsTr("Research & rank options"),
            mode: "research",
            goal: qsTr("Research the best current options for my topic from primary sources, compare trade-offs in a table, and highlight the top pick.")
        }
    ]
    readonly property var suggestedFollowups: {
        if (pane.running || pane.conversation.length === 0)
            return []
        const items = []
        const pushUnique = entry => {
            if (items.length < 3 && !items.some(existing => existing.label === entry.label))
                items.push(entry)
        }
        if (pane.collectedEventCount > 0) {
            pushUnique({
                label: qsTr("Draft study timeline"),
                mode: "ask",
                prompt: qsTr("Summarize the collected calendar events chronologically with preparation reminders and study milestones.")
            })
        }
        if (pane.latestTurnHasTable || pane.earlierTableExpanded) {
            pushUnique({
                label: qsTr("Highlight top pick"),
                mode: "ask",
                prompt: qsTr("Rank the options in the comparison table by overall value, call out the top pick, and list any missing specs or caveats.")
            })
            pushUnique({
                label: qsTr("Check newer deals"),
                mode: "research",
                prompt: qsTr("Verify whether better current prices or newer models exist for the top options in our comparison table.")
            })
        }
        pushUnique({
            label: qsTr("Action checklist"),
            mode: "ask",
            prompt: qsTr("Turn this answer into a concise, prioritized action checklist with next steps.")
        })
        pushUnique({
            label: qsTr("Cross-check sources"),
            mode: "research",
            prompt: qsTr("Cross-check the key claims from our last answer against primary independent sources.")
        })
        return items
    }
    readonly property var matchingSkills: {
        const text = prompt.text.trim()
        if (shell.privateWindow || running || !text.startsWith("/") || text.includes("\n"))
            return []
        const query = text.slice(1).toLowerCase()
        const companion = workspace.selectedCompanion
        return workspace.workflows.filter(entry => (!entry.scope || entry.scope === companion)
                && entry.title.toLowerCase().includes(query))
            .sort((left, right) => Number(Boolean(right.scope)) - Number(Boolean(left.scope)))
    }
    readonly property var savedPlan: !shell.privateWindow && chatId
        ? workspace.savedDelegations.find(entry => entry.chatId === chatId) || null : null

    function activeProviderId() {
        void pane.modelPrefsRevision
        return typeof agentProviders !== "undefined" && agentProviders
            ? (agentProviders.activeProvider || "codex") : "codex"
    }

    function providerDisplayName(providerId) {
        if (typeof agentProviders !== "undefined" && agentProviders) {
            const info = agentProviders.providerDetails(providerId)
            if (info && info.name)
                return info.name
        }
        if (providerId === "claude")
            return qsTr("Claude Code")
        if (providerId === "gemini")
            return qsTr("Gemini CLI")
        if (providerId === "antigravity")
            return qsTr("Antigravity CLI")
        return qsTr("OpenAI Codex")
    }

    function providerShortName(providerId) {
        if (typeof agentProviders !== "undefined" && agentProviders) {
            const info = agentProviders.providerDetails(providerId)
            if (info && info.shortName)
                return info.shortName
        }
        if (providerId === "claude")
            return "Claude"
        if (providerId === "gemini")
            return "Gemini"
        if (providerId === "antigravity")
            return "Antigravity"
        return "Codex"
    }

    function activeModelOptions(provider = activeProviderId()) {
        const opts = typeof modelPrefs !== "undefined" && modelPrefs
            ? modelPrefs.effectiveOptionsForProvider(chatId, provider) : ({})
        return Object.assign({ provider }, opts)
    }

    function activeModelLabel() {
        void pane.modelPrefsRevision
        const catalogModels = typeof codexCatalog !== "undefined" && codexCatalog ? codexCatalog.models : []
        void catalogModels
        const opts = activeModelOptions()
        const provider = opts.provider || "codex"
        const shortLabel = providerShortName(provider)
        if (!opts.model && !opts.effort)
            return shortLabel
        let modelName = opts.model || ""
        let effortText = opts.effort || ""
        if (provider === "codex" && typeof codexCatalog !== "undefined" && codexCatalog) {
            const resolved = codexCatalog.resolveSelection(opts)
            modelName = resolved?.modelLabel || opts.model || shortLabel
            effortText = opts.effort ? (resolved?.effortLabel || opts.effort) : ""
        } else if (!modelName) {
            modelName = shortLabel
        }
        const prefix = (provider !== "codex" && modelName !== shortLabel) ? (shortLabel + " · " + modelName) : modelName
        return effortText ? prefix + " · " + effortText : prefix
    }

    function openModelPicker(preferChatScope = true) {
        if (!shell.requireProvider())
            return
        if (typeof modelPrefs !== "undefined" && modelPrefs && typeof codexCatalog !== "undefined" && codexCatalog)
            modelPickerDialog.showFor(chatId, preferChatScope)
    }

    function persistDraft() {
        draftTimer.stop()
        if (shell.privateWindow || (!chatId && !prompt.text.trim()))
            return
        const id = chatHistory.saveDraft(chatId, prompt.text)
        if (!id) {
            status = qsTr("Could not save this chat to the profile.")
            return
        }
        if (workspace.selectedCompanion)
            chatHistory.setCompanion(id, workspace.selectedCompanion)
        if (!chatHistory.chat(id).provider)
            chatHistory.setProvider(id, activeProviderId())
        if (id !== chatId) {
            chatId = id
            chatHistory.select(id)
            chatTitle = chatHistory.chat(id).title
        }
    }

    function openChat(id, saveCurrent = true) {
        if (!canSwitchChat || (shell.privateWindow && id))
            return false
        if (id && chatId === id)
            return true
        if (saveCurrent && draftTimer.running)
            persistDraft()
        if (saveCurrent)
            saveReadingPosition()
        draftTimer.stop()
        if (!shell.privateWindow && !chatHistory.select(id))
            return false

        if (chatId && followups.length)
            heldFollowups[chatId] = followups
        const entry = id ? chatHistory.chat(id) : {}
        const run = delegations.forChat(id)
        followups = id ? heldFollowups[id] || (entry.queue || []).map(request => Object.assign(
            { tabId: -1, pageUrl: "", revision: -1, visiblePages: [] }, request)) : []
        delete heldFollowups[id]
        sendingFollowups = false
        chatId = id
        chatTitle = entry.title || ""
        conversation = entry.turns || []
        expandedReplies = Boolean(entry.expandedReplies)
        transcriptScroll.restore(!run && !followups.length ? entry.readingFraction ?? 1 : 1)
        earlierTableExpanded = false
        phase = run ? "delegated" : "idle"
        mode = run ? "delegate" : "operate"
        requestMode = run?.requestedMode || "auto"
        goal = run ? run.goal : conversation[conversation.length - 2]?.text || ""
        resultText = run ? "" : conversation[conversation.length - 1]?.text || ""
        status = ""
        trace = []
        suggestedUrl = ""
        suggestedFind = ""
        workflowMode = ""
        sourceGeneration++
        sourceDeadline.stop()
        sourceTab = -1
        filePicker.cancel()
        documentAttachments.cancel()
        sourceMessage = ""
        mentionFeedback = false
        mentions.dismissed = ""
        attachedPages = []
        includePage.checked = !shell.privateWindow
        includeMemory.checked = !shell.privateWindow
        loadingChat = true
        prompt.text = entry.draft || ""
        loadingChat = false
        return true
    }

    function forgetChat(id) {
        if (chatId === id)
            openChat("", false)
        delete heldFollowups[id]
    }

    function clearActiveChatAfterReset() {
        generation++
        settle.stop()
        responseDeadline.stop()
        draftTimer.stop()
        heldFollowups = {}
        followups = []
        sendingFollowups = false
        chatId = ""
        chatTitle = ""
        conversation = []
        expandedReplies = false
        transcriptScroll.restore(1)
        earlierTableExpanded = false
        phase = "idle"
        backend.stop()
        goal = ""
        resultText = ""
        status = ""
        trace = []
        suggestedUrl = ""
        suggestedFind = ""
        workflowMode = ""
        attachedPages = []
        loadingChat = true
        prompt.text = ""
        loadingChat = false
    }

    function startNewChat() {
        if (openChat(""))
            prompt.forceActiveFocus()
    }

    function ensureSavedChat() {
        if (chatId)
            return true
        if (draftTimer.running)
            persistDraft()
        if (chatId)
            return true
        const id = chatHistory.createChat()
        if (!id || !chatHistory.select(id)) {
            status = qsTr("Could not save this chat to the profile.")
            return false
        }
        chatId = id
        chatTitle = chatHistory.chat(id).title
        return true
    }

    function exportResult(pdf) {
        const path = workspace.exportReport(goal, resultText, pdf, replyTable)
        status = path ? qsTr("Exported to %1").arg(path) : qsTr("Could not export the report.")
    }

    function formatElapsed(seconds) {
        const total = Math.max(0, Math.floor(Number(seconds) || 0))
        if (total < 60)
            return qsTr("%1s").arg(total)
        const mins = Math.floor(total / 60)
        const secs = total % 60
        return qsTr("%1m %2s").arg(mins).arg(secs < 10 ? "0" + secs : String(secs))
    }

    function openComparisonTabs(urls) {
        const result = shell.openComparisonTabs(urls, shell.chatLayout !== "side" ? chatId : "")
        if (result.message)
            status = result.message
        return result.opened
    }

    function previousTurns() {
        const context = []
        for (let i = conversation.length - 2; i >= Math.max(0, conversation.length - 6); i -= 2) {
            const reply = conversation[i + 1]
            const text = reply.table ? reply.text.slice(0, 1100) + workspace.tableText(reply.table).slice(0, 1500)
                : reply.text.slice(0, 2100)
            const pair = [{ role: "user", text: conversation[i].text.slice(0, 1600) },
                { role: "assistant", text }]
            if (JSON.stringify([...pair, ...context]).length > 12000)
                break
            context.unshift(...pair)
        }
        return context.length ? JSON.stringify(context) : ""
    }

    Component.onCompleted: {
        if (!shell.privateWindow && chatHistory.selected)
            openChat(chatHistory.selected)
    }

    Timer { id: draftTimer; interval: 450; onTriggered: pane.persistDraft() }
    Connections {
        target: chatHistory
        function onChanged() {
            if (pane.chatId)
                pane.chatTitle = chatHistory.chat(pane.chatId).title || ""
        }
    }

    function loadWorkflow(entry) {
        if (running || (entry.scope && entry.scope !== workspace.selectedCompanion))
            return false
        prompt.text = entry.goal
        workflowMode = entry.mode
        status = qsTr("Review the workflow, then choose Run workflow.")
        prompt.forceActiveFocus()
        return true
    }

    function attachProjectSource(project) {
        if (!project || !project.name)
            return
        const lines = []
        if (project.description)
            lines.push(project.description)
        const links = project.links || []
        if (links.length) {
            lines.push("Links:")
            for (let i = 0; i < links.length; i++)
                lines.push("- " + (links[i].title || links[i].url) + " (" + links[i].url + ")")
        }
        const notes = project.notes || []
        if (notes.length) {
            lines.push("Notes:")
            for (let i = 0; i < notes.length; i++)
                lines.push("- " + notes[i])
        }
        const content = lines.join("\n").slice(0, 6000) || project.name
        attachedPages = [...attachedPages, { name: qsTr("Project: %1").arg(project.name), page: "", text: content }]
        status = qsTr("Attached project “%1” to sources.").arg(project.name)
    }

    function attachPage(id) {
        collectPageSource(id, false)
    }

    function attachSelection(id) {
        collectPageSource(id, true)
    }

    function collectPageSource(id, selectionOnly, onAttached = null) {
        const page = shell.tabPage(id)
        if (!page || page.loading || !workspace.isWebUrl(page.url)) {
            sourceMessage = qsTr("Choose a page that has finished loading.")
            return
        }
        const key = selectionOnly ? "selection:" + id : id
        if (attachedPages.length >= 4 && !attachedPages.some(entry => entry.tabId === key)) {
            sourceMessage = qsTr("Remove a source before attaching another.")
            return
        }
        const ticket = ++sourceGeneration
        const revision = page.revision
        sourceMessage = qsTr("Reading the selected tab…")
        sourceTab = id
        sourceDeadline.restart()
        page.runJavaScript(workspace.researchScript(selectionOnly), 1, function(data) {
            if (ticket !== sourceGeneration)
                return
            sourceDeadline.stop()
            sourceTab = -1
            if (shell.tabPage(id) !== page || page.revision !== revision || !data?.page) {
                sourceMessage = qsTr("The selected tab changed. Choose it again.")
                return
            }
            if (selectionOnly && !data.text) {
                sourceMessage = qsTr("Select some text in this page first.")
                return
            }
            const title = data.title || data.page
            attachedPages = [...attachedPages.filter(entry => entry.tabId !== key), {
                tabId: key, title: selectionOnly ? qsTr("Selection from %1").arg(title) : title,
                page: data.page, text: data.text.slice(0, 4000)
            }]
            sourceMessage = selectionOnly ? qsTr("Selected text attached.") : qsTr("Page attached.")
            if (onAttached)
                onAttached(title)
        })
    }

    function mentionChoices(query) {
        const tabs = shell.tabMetadata(true, query).map(entry => ({
            kind: "tab", id: entry.id, title: entry.title || entry.page, page: entry.page
        }))
        const chats = shell.privateWindow ? [] : chatHistory.search(query, false, true)
            .filter(entry => entry.id !== chatId).slice(0, 8).map(entry => ({
                kind: "chat", id: entry.id, title: entry.title
            }))
        return tabs.concat(chats)
    }

    function attachMention(entry, token) {
        mentionFeedback = true
        const draft = prompt.text
        const insertTitle = title => {
            if (prompt.text !== draft)
                return
            const name = title.trim().replace(/\s+/g, " ")
            const label = name.slice(0, Math.min(100, 4000 - draft.length + token.end - token.start))
            prompt.text = draft.slice(0, token.start) + label + draft.slice(token.end)
            prompt.cursorPosition = token.start + label.length
            mentions.dismissed = prompt.text.slice(0, prompt.cursorPosition)
        }
        if (entry.kind === "tab") {
            const page = shell.tabPage(entry.id)
            if (!page || String(page.url).split(/[?#]/)[0].slice(0, 450) !== entry.page) {
                sourceMessage = qsTr("The selected tab changed. Choose it again.")
                return
            }
            collectPageSource(entry.id, false, insertTitle)
            return
        }
        if (shell.privateWindow)
            return
        const chat = chatHistory.chat(entry.id)
        if (!chat.id || chat.archived || !chat.turns.length) {
            sourceMessage = qsTr("That chat is no longer available to attach.")
            return
        }
        const key = "chat:" + chat.id
        const others = attachedPages.filter(source => source.tabId !== key)
        if (others.length >= 4) {
            sourceMessage = qsTr("Remove a source before attaching another.")
            return
        }
        const excerpt = chat.turns.slice(-6).map(turn => {
            const speaker = turn.role === "user" ? qsTr("You") : qsTr("Companion")
            const table = turn.table ? workspace.tableText(turn.table).slice(0, 320) : ""
            return speaker + "\n" + turn.text.slice(0, 600) + table
        }).join("\n\n").slice(0, 4000)
        attachedPages = [...others, { tabId: key, title: chat.title, page: "", text: excerpt }]
        sourceMessage = qsTr("Chat excerpt attached.")
        insertTitle(chat.title)
    }

    function insertDictation(words) {
        if (running) {
            status = qsTr("Dictation is saved in Meetings.")
            return
        }
        const text = prompt.text.trimEnd() + (prompt.text.trim() ? " " : "") + words
        prompt.text = text.slice(0, 4000)
        status = text.length > 4000 ? qsTr("The full dictation is saved in Meetings.") : ""
        prompt.forceActiveFocus()
    }

    function clearWorkspaceContext(stale = false) {
        if (!hasWorkspaceContext)
            return
        attachedPages = attachedPages.filter(entry => entry.tabId !== "workspace:context")
        if (stale)
            status = qsTr("Workspace changed. Review the context again to attach it.")
    }

    function attachWorkspaceContext(text) {
        if (shell.privateWindow || !text)
            return
        if (attachTextSource("workspace:context", qsTr("Workspace context"), text))
            status = qsTr("Workspace context attached.")
    }

    function attachMeeting(id, title, text) {
        if (attachTextSource("meeting:" + id, title, text))
            status = text.length > 12000 ? qsTr("Attached the first part of the transcript.") : qsTr("Transcript attached.")
    }

    function attachTextSource(key, title, text) {
        const others = attachedPages.filter(entry => entry.tabId !== key)
        if (others.length >= 4) {
            status = qsTr("Remove a source before attaching another.")
            return false
        }
        attachedPages = [...others, { tabId: key, title, page: "", text: text.slice(0, 12000) }]
        return true
    }

    function attachDocuments(urls) {
        if (documentAttachments.read(urls))
            sourceMessage = qsTr("Reading documents…")
    }

    function receiveDocuments(documents) {
        let count = 0
        let truncated = false
        const issues = []
        let sources = attachedPages.slice()
        for (const excerpt of documents) {
            if (excerpt.error) {
                issues.push(excerpt.error)
                continue
            }
            const key = "file:" + String(excerpt.url)
            const existing = sources.findIndex(entry => entry.tabId === key)
            if (existing < 0 && sources.length >= 4) {
                issues.push(qsTr("Remove a source before attaching another."))
                break
            }
            const source = { tabId: key, title: excerpt.title, page: "", text: excerpt.text }
            if (existing < 0)
                sources.push(source)
            else
                sources[existing] = source
            truncated = truncated || excerpt.truncated
            count++
        }
        attachedPages = sources
        const result = count ? (truncated ? qsTr("Text excerpts attached.") : qsTr("Documents attached.")) : ""
        sourceMessage = [result, ...issues].filter(Boolean).join(" ")
        if (!sourceDialog.visible)
            status = sourceMessage
    }

    Connections {
        target: filePicker
        function onFilesSelected(urls) { pane.attachDocuments(urls) }
        function onFailed(message) { pane.sourceMessage = message }
    }
    Connections {
        target: documentAttachments
        function onFinished(results) { pane.receiveDocuments(results) }
    }

    function draftRequest(selectedMode) {
        // Explicit Operate targets the active tab. Other modes receive only
        // the pages selected at send or queue time, including their URLs.
        const operate = selectedMode === "operate"
        const pages = includePage.checked && !operate ? shell.visiblePageContext() : []
        const active = operate && shell.page ? {
            id: shell.activeTabId, url: String(shell.page.url), revision: shell.page.revision
        } : pages[0]
        return {
            text: prompt.text.trim(),
            mode: selectedMode,
            browserPermissions: shell.browserPermissions,
            tabId: active?.id ?? -1,
            pageUrl: active?.url || "",
            revision: active?.revision ?? -1,
            includePage: includePage.checked,
            visiblePages: pages,
            instructions: workspace.instructions,
            useMemory: !shell.privateWindow && !hasWorkspaceContext && memoryAvailable && includeMemory.checked,
            memoryOwner: workspace.selectedCompanion,
            sources: attachedPages.map(entry => ({ name: entry.title, page: entry.page, text: entry.text,
                                                   workspaceContext: entry.tabId === "workspace:context" }))
        }
    }

    function start(selectedMode) {
        if (!shell.requireProvider())
            return
        const request = draftRequest(selectedMode)
        if (!request.text || !ready || !sourcesReady)
            return
        if (!shell.privateWindow && chatId && conversation.length > 0) {
            const existingProvider = chatHistory.chat(chatId).provider || "codex"
            const nextProvider = activeProviderId()
            if (existingProvider && existingProvider !== nextProvider) {
                pendingCrossProviderRequest = request
                pendingChatProvider = existingProvider
                crossProviderDialog.open()
                return
            }
        }
        if (draftTimer.running)
            persistDraft()
        clearPrompt()
        startRequest(request)
    }

    function sendDraft() {
        start(workflowMode || modePicker.currentValue)
    }

    function clearPrompt() {
        loadingChat = true
        prompt.clear()
        loadingChat = false
        mentionFeedback = false
        mentions.dismissed = ""
    }

    function queueFollowup(first = false) {
        const request = draftRequest(workflowMode || (running ? requestMode : modePicker.currentValue))
        if (!request.text || !sourcesReady)
            return
        if (!replaceFollowups(first ? [request, ...followups] : [...followups, request], ""))
            return
        clearPrompt()
        attachedPages = []
        if (first && running)
            cancel()
        sendingFollowups = true
    }

    function replaceFollowups(pending, draft) {
        if (!shell.privateWindow) {
            const id = chatHistory.saveQueue(chatId, pending, draft)
            if (!id) {
                status = qsTr("Could not save this chat to the profile.")
                return false
            }
            if (id !== chatId) {
                chatId = id
                chatHistory.select(id)
                chatTitle = chatHistory.chat(id).title
            }
        }
        draftTimer.stop()
        followups = pending
        return true
    }

    function steer(index) {
        const request = followups[index]
        if (!request)
            return
        if (!replaceFollowups([request, ...followups.filter((entry, position) => position !== index)], prompt.text))
            return
        if (running)
            cancel()
        sendingFollowups = true
    }

    function startFollowing() {
        if (!ready || !followups.length)
            return
        if (!shell.requireProvider()) {
            sendingFollowups = false
            return
        }
        if (!shell.privateWindow && chatId && conversation.length > 0
                && (chatHistory.chat(chatId).provider || "codex") !== activeProviderId()) {
            sendingFollowups = false
            status = qsTr("The provider changed. Move the queued message to the draft to review it before sending.")
            return
        }
        const request = followups[0]
        if (request.reviewPage) {
            sendingFollowups = false
            status = qsTr("Review the queued message’s page in the draft before sending it.")
            return
        }
        const operationTargetChanged = request.mode === "operate" && request.pageUrl
            && !contextPageMatches({ id: request.tabId, revision: request.revision, url: request.pageUrl })
        if (operationTargetChanged || !request.visiblePages.every(contextPageMatches)) {
            sendingFollowups = false
            status = qsTr("A queued message’s page changed. Move the message back to the draft to review it.")
            return
        }
        if (!replaceFollowups(followups.slice(1), prompt.text)) {
            sendingFollowups = false
            return
        }
        sendingFollowups = true
        startRequest(request)
    }

    function editFollowup(index) {
        const request = followups[index]
        if (!request || prompt.text.trim())
            return
        if (!replaceFollowups(followups.filter((entry, position) => position !== index), request.text))
            return
        prompt.text = request.text
        workflowMode = request.mode
        includePage.checked = request.includePage
        if (!request.sources.some(entry => entry.workspaceContext))
            includeMemory.checked = Boolean(request.useMemory)
        attachedPages = request.sources.map((entry, position) => ({
            tabId: entry.workspaceContext ? "workspace:context" : "queued:" + position,
            title: entry.name, page: entry.page, text: entry.text
        }))
        prompt.forceActiveFocus()
    }

    function startRequest(request) {
        generation++
        workflowMode = ""
        mode = request.mode
        requestMode = request.mode
        runProvider = activeProviderId()
        runPermissions = request.browserPermissions || workspace.defaultBrowserPermissions()
        approvedSites = workspace.requestedSites(request.text)
        if (request.mode === "operate" || request.includePage)
            rememberSite(request.pageUrl)
        goal = request.text
        lastFailedGoal = ""
        lastFailedMode = ""
        runInstructions = request.instructions
        runUsesMemory = Boolean(request.useMemory) && !shell.privateWindow
        runMemoryOwner = request.memoryOwner || ""
        runMemory = runUsesMemory ? workspace.memoryContext(runMemoryOwner) : ""
        runSources = request.sources.map(entry => ({ name: entry.name, page: entry.page, text: entry.text }))
        if (request.sources.some(entry => entry.workspaceContext))
            clearWorkspaceContext()
        if (!shell.privateWindow && typeof companionExtras !== "undefined" && companionExtras && runMemoryOwner) {
            const filesText = companionExtras.filesContext(runMemoryOwner)
            if (filesText)
                runSources = [{ name: runMemoryOwner, page: "", text: filesText }, ...runSources]
        }
        visiblePagesToRead = request.visiblePages
        taskTab = request.tabId
        trace = []
        nextAction = null
        pendingUserPrompt = null
        pendingAgentMcpCall = null
        operateFeedback = []
        resultText = ""
        suggestedUrl = ""
        suggestedFind = ""
        pageRevision = -1
        snapshot = null
        loadChecks = 0
        if (visiblePagesToRead.length) {
            phase = "context"
            inspectVisiblePages()
        } else if (mode === "delegate") {
            startDelegation(request.pageUrl)
        } else if (mode === "operate" && request.pageUrl) {
            inspect()
        } else if (mode === "operate") {
            pageRevision = -1
            snapshot = { url: "", text: "", controls: [] }
            askModel(snapshot)
        } else {
            askModel(null)
        }
    }

    function startDelegation(address, proposed = null) {
        if (!shell.privateWindow && !ensureSavedChat()) {
            stopWith(qsTr("Could not save this chat to the profile."))
            return
        }
        const run = delegations.createRun(chatId)
        if (!run) {
            stopWith(qsTr("Could not start the delegated run."))
            return
        }
        phase = "delegated"
        run.requestedMode = requestMode
        run.browserPermissions = runPermissions
        run.modelOptions = activeModelOptions(runProvider)
        if (proposed) {
            run.setContext(goal, runInstructions, previousTurns(), runSources, runUsesMemory, runMemoryOwner)
            run.presentPlan(proposed.summary, proposed.assignments)
        } else {
            run.start(goal, address, runInstructions, previousTurns(), runSources, runUsesMemory, runMemoryOwner)
        }
    }

    function reviewSavedPlan(id) {
        if (!canSwitchChat || shell.privateWindow || !sourcesReady || !shell.requireProvider())
            return false
        const plan = workspace.savedDelegations.find(entry => entry.planId === id)
        if (!plan || delegations.forChat(plan.chatId) || !openChat(plan.chatId))
            return false
        const run = delegations.createRun(plan.chatId)
        if (!run)
            return false
        if (!run.restore(plan)) {
            delegations.release(run)
            return false
        }
        sendingFollowups = false
        run.planId = plan.planId
        run.modelOptions = activeModelOptions()
        goal = plan.goal
        mode = "delegate"
        requestMode = run.requestedMode
        trace = []
        resultText = ""
        suggestedUrl = ""
        suggestedFind = ""
        phase = "delegated"
        return true
    }

    function contextPageMatches(entry) {
        const page = shell.tabPage(entry.id)
        return shell.canUseTab(entry.id) && page && page.revision === entry.revision && String(page.url) === entry.url
    }

    function rememberSite(address) {
        const origin = workspace.browserOrigin(address)
        if (origin && !approvedSites.includes(origin))
            approvedSites = [...approvedSites, origin]
    }

    function stepDecision(step, permissions) {
        const decision = workspace.browserActionDecision(permissions, step.action, snapshot?.controls || [])
        if (decision !== "allow")
            return decision
        if (step.requiresReview || (step.address && !approvedSites.includes(workspace.browserOrigin(step.address))))
            return "ask"
        return "allow"
    }

    function setTaskPermissions(permissions, resumeSafe = false) {
        if (!running)
            return false
        if (phase === "delegated" && browserTeam)
            browserTeam.updateBrowserPermissions(permissions)
        else {
            runPermissions = permissions
            if (phase === "approval" && nextAction && !nextAction.mcp && !nextAction.siteReview) {
                const decision = stepDecision(nextAction, runPermissions)
                if (decision === "block")
                    stopWith(qsTr("Browser permissions block this step. %1").arg(nextAction.description))
                else if (resumeSafe && decision === "allow")
                    performApprovedStep(true)
            }
        }
        return true
    }

    function pageStillBlocking(page) {
        if (!page || !page.loading)
            return false
        const progress = Number(page.loadProgress || 0)
        return !(loadChecks >= 10 && progress >= 80)
    }

    function inspectVisiblePages() {
        const entries = visiblePagesToRead
        const pages = entries.map(entry => shell.tabPage(entry.id))
        const changed = qsTr("A visible page changed before it could be included.")
        if (!entries.every(contextPageMatches)) {
            stopWith(changed)
            return
        }
        status = qsTr("Reading visible pages…")
        if (pages.some(page => pageStillBlocking(page))) {
            if (++loadChecks <= 85)
                settle.schedule()
            else
                stopWith(qsTr("The page is taking too long to load."))
            return
        }
        const failed = pages.find(page => page.failure)
        if (failed) {
            stopWith(failed.failure)
            return
        }

        const ticket = generation
        const script = workspace.researchScript(false, false)
        const excerpts = []
        let remaining = entries.length
        responseDeadline.restart()
        pages.forEach((page, index) => {
            page.runJavaScript(script, 1, data => {
                if (ticket !== generation || phase !== "context")
                    return
                if (!data?.page || !entries.every(contextPageMatches)) {
                    stopWith(changed)
                    return
                }
                excerpts[index] = {
                    name: data.title || data.page,
                    page: data.page,
                    text: data.text.slice(0, index === 0 && mode !== "delegate" ? 8500 : 4000)
                }
                if (--remaining === 0)
                    useVisiblePages(entries, excerpts)
            })
        })
    }

    function useVisiblePages(entries, excerpts) {
        responseDeadline.stop()
        if (mode === "delegate") {
            runSources = [...runSources, ...excerpts]
            startDelegation(excerpts[0].page)
            return
        }
        taskTab = entries[0].id
        pageRevision = entries[0].revision
        runSources = [...runSources, ...excerpts.slice(1)]
        askModel({ url: excerpts[0].page, text: excerpts[0].text, name: excerpts[0].name })
    }

    Timer {
        interval: 80
        repeat: true
        running: pane.sendingFollowups && pane.ready && pane.followups.length > 0
        onTriggered: pane.startFollowing()
    }

    function recordRun(state, result) {
        if (!shell.privateWindow && goal) {
            const summary = trace.length ? trace.map((step, index) => (index + 1) + ". " + step).join("\n") + "\n\n" : ""
            workspace.recordRun(goal, mode, state, summary + result)
        }
    }

    function clearTargetHighlight() {
        if (taskTab < 0)
            return
        const page = shell.tabPage(taskTab)
        if (page && workspace.isWebUrl(page.url))
            page.runJavaScript(workspace.pageScript({ kind: "clear_highlight" }, ""), 1, function() {})
    }

    function highlightProposedStep(action, description) {
        if (!snapshot?.id || !action || !action.target || action.target <= 0)
            return
        if (!["click", "type", "select", "press_key"].includes(action.kind))
            return
        const page = shell.tabPage(taskTab)
        if (!page || !workspace.isWebUrl(page.url))
            return
        page.runJavaScript(workspace.pageScript({ kind: "highlight", target: action.target, value: description || "" }, snapshot.id), 1, function() {})
    }

    function takeOver() {
        if (!operating)
            return
        const tab = taskTab
        stopTask(true)
        if (tab >= 0 && shell.canUseTab(tab))
            shell.chooseTab(tab)
    }

    function cancel() {
        stopTask(false)
    }

    function stopTask(handoff) {
        sendingFollowups = false
        if (!running)
            return
        if (phase === "delegated") {
            delegations.pause(browserTeam)
            return
        }
        clearTargetHighlight()
        generation++
        settle.stop()
        responseDeadline.stop()
        if (phase === "approval" && nextAction)
            trace = [...trace, qsTr("Not run · %1").arg(nextAction.description)]
        nextAction = null
        pendingUserPrompt = null
        pendingAgentMcpCall = null
        phase = "idle"
        operateUserReplyField.clear()
        backend.stop()
        researchGroup.stop()
        status = handoff ? qsTr("You took over the tab. Automatic steps stopped.") : qsTr("Task stopped.")
        recordRun("stopped", status)
    }

    function stopWith(message, journal = true) {
        backend.endOperateSession()
        clearTargetHighlight()
        settle.stop()
        responseDeadline.stop()
        nextAction = null
        pendingUserPrompt = null
        pendingAgentMcpCall = null
        phase = "idle"
        status = message
        if (message) {
            sendingFollowups = false
            if (journal && goal) {
                lastFailedGoal = goal
                lastFailedMode = requestMode || "auto"
            }
            if (journal)
                recordRun("blocked", message)
            if (!prompt.text.trim()) {
                prompt.text = goal
                workflowMode = requestMode
            }
        } else {
            lastFailedGoal = ""
            lastFailedMode = ""
        }
    }

    function inspect() {
        const page = shell.tabPage(taskTab)
        if (!page || !workspace.isWebUrl(page.url)) {
            stopWith(qsTr("The task’s browser tab is no longer available."))
            return
        }
        if (mode === "operate" && !shell.privateWindow)
            backend.prewarmOperateSession(sessionOptions(activeModelOptions(runProvider)))
        phase = "reading"
        status = qsTr("Inspecting the page…")
        if (pageStillBlocking(page)) {
            if (++loadChecks <= 85) {
                settle.schedule()
                return
            }
            stopWith(qsTr("The page is taking too long to load."))
            return
        }
        if (page.failure) {
            stopWith(page.failure)
            return
        }
        // A redirect or a manual page change can leave an approved origin.
        // Pause before reading the destination or sharing its contents.
        const origin = workspace.browserOrigin(page.url)
        if (!approvedSites.includes(origin)) {
            pageRevision = page.revision
            snapshot = null
            nextAction = { siteReview: true, address: origin,
                description: qsTr("Allow this task to inspect and use %1?").arg(origin) }
            phase = "approval"
            status = qsTr("Review the new site before continuing.")
            return
        }
        const ticket = generation
        const revision = page.revision
        responseDeadline.restart()
        page.runJavaScript(workspace.pageScript(), 1, function(data) {
            if (ticket !== generation || phase !== "reading")
                return
            responseDeadline.stop()
            if (shell.tabPage(taskTab) !== page || page.revision !== revision || !data?.id) {
                stopWith(qsTr("The page changed while the companion inspected it."))
                return
            }
            pageRevision = revision
            snapshot = data
            askModel(data)
        })
    }

    Binding {
        target: backend
        property: "allowCodexSessionConfig"
        value: !pane.shell.privateWindow && typeof agentProviders !== "undefined"
            && Boolean(agentProviders?.allowCodexSessionConfig)
    }

    function askModel(data) {
        const modelOpts = activeModelOptions(runProvider)
        if (mode === "research") {
            phase = "research"
            snapshot = data
            status = qsTr("Researching primary and independent sources…")
            researchGroup.start(goal, previousTurns(), runInstructions, chatId, modelOpts)
            return
        }
        phase = "thinking"
        const automatic = mode === "auto"
        if (automatic)
            snapshot = data
        status = automatic ? qsTr("Considering the request…")
            : qsTr("Waiting for %1…").arg(providerDisplayName(modelOpts.provider || activeProviderId()))
        backend.askWithContext(Object.assign(sessionOptions(modelOpts), {
            browser_state: data && mode === "operate" ? {
                page: data.url, text: data.text, controls: data.controls,
                tabs: requestMode !== "auto" || pageRevision >= 0 ? shell.tabMetadata() : [],
                permissions: runPermissions,
                collected_items: typeof taskScratchpad !== "undefined" && taskScratchpad
                    ? taskScratchpad.contextPayload(chatId || "active") : [],
                mcp_tools: !shell.privateWindow && typeof mcpClient !== "undefined" && mcpClient
                    ? mcpClient.allTools() : [],
                user_feedback: operateFeedback,
                steps: trace, remaining: actionLimit - trace.length
            } : "",
            page: data?.url || "",
            content: data && mode !== "operate" ? data.text : "",
            sources: runSources,
            previous_turns: previousTurns(),
            user_instructions: pane.runInstructions,
            user_memory: pane.runMemory
        }))
    }

    function sessionOptions(modelOpts) {
        return {
            question: goal,
            usage_chat: chatId,
            provider: modelOpts.provider || activeProviderId(),
            model: modelOpts.model || "",
            effort: modelOpts.effort || "",
            browser_role: mode === "auto" ? "auto" : "",
            operate_tab: mode === "operate",
            operate_session: mode === "operate" && !shell.privateWindow ? String(generation) : "",
            result_table: true,
        }
    }

    function routeAutomaticReply() {
        switch (backend.route) {
        case "answer":
            mode = "ask"
            return false
        case "delegate":
            mode = "delegate"
            if (snapshot?.url)
                runSources = [...runSources, { name: snapshot.name, page: snapshot.url, text: snapshot.text.slice(0, 4000) }]
            startDelegation(snapshot?.url || "", { summary: backend.answer, assignments: backend.assignments })
            break
        case "research":
            mode = "research"
            askModel(snapshot)
            break
        case "operate":
            mode = "operate"
            if (backend.action.kind === "navigate") {
                resultText = backend.answer
                propose(backend.action)
            } else if (visiblePagesToRead.length) {
                if (contextPageMatches(visiblePagesToRead[0]))
                    inspect()
                else
                    stopWith(qsTr("The page changed. Start again to review fresh controls."))
            } else {
                snapshot = { url: "", text: "", controls: [] }
                askModel(snapshot)
            }
            break
        default:
            stopWith(qsTr("The companion could not choose a workflow. Try again or select a mode."))
        }
        return true
    }

    function continueAfterUserPrompt(replyText = "") {
        if (phase !== "waiting_user" || !pendingUserPrompt)
            return
        const promptEntry = pendingUserPrompt
        const reply = String(replyText || "").trim().slice(0, 800)
        if (promptEntry.kind === "ask_user" && !reply)
            return
        operateFeedback = [...operateFeedback.slice(-5), {
            request: promptEntry.message,
            reply: promptEntry.kind === "ask_user" ? reply : "",
            continued: true
        }]
        trace = [...trace, promptEntry.kind === "ask_user"
            ? qsTr("User answered: %1").arg(reply.slice(0, 120))
            : qsTr("User completed manual step")]
        pendingUserPrompt = null
        loadChecks = 0
        if (taskTab >= 0 && shell.tabPage(taskTab) && workspace.isWebUrl(shell.tabPage(taskTab).url))
            inspect()
        else
            askModel(snapshot || { url: "", text: "", controls: [] })
    }

    function summarizeFields(fields) {
        if (!fields)
            return ""
        const parts = []
        const keys = Object.keys(fields)
        for (let i = 0; i < keys.length && parts.length < 4; i++) {
            const val = fields[keys[i]]
            if (val)
                parts.push(keys[i] + ": " + val)
        }
        return parts.join(" · ")
    }

    function propose(action, remaining = []) {
        if (action.kind === "mcp_call") {
            if (shell.privateWindow || typeof mcpClient === "undefined" || !mcpClient) {
                stopWith(qsTr("MCP tools are unavailable in this window."))
                return
            }
            let payload = null
            try {
                payload = JSON.parse(String(action.value || ""))
            } catch (e) {
                payload = null
            }
            const serverId = payload && typeof payload.serverId === "string" ? payload.serverId.trim() : ""
            const toolName = payload && typeof payload.tool === "string" ? payload.tool.trim() : ""
            const args = payload && payload.arguments && typeof payload.arguments === "object" && !Array.isArray(payload.arguments)
                ? payload.arguments : {}
            if (!serverId || !toolName) {
                stopWith(qsTr("The companion proposed an invalid MCP tool call."))
                return
            }
            const perm = mcpClient.toolPermission(serverId, toolName)
            if (perm === "block") {
                stopWith(qsTr("MCP permissions block “%1”.").arg(toolName))
                return
            }
            const toolEntry = mcpClient.allTools().find(item => item.serverId === serverId && item.name === toolName)
            if (!toolEntry) {
                stopWith(qsTr("The companion proposed an unknown or disabled MCP tool."))
                return
            }
            const description = qsTr("Run MCP tool “%1” on %2").arg(toolEntry.name).arg(toolEntry.serverName)
            nextAction = {
                action,
                description,
                address: "",
                mcp: {
                    serverId: toolEntry.serverId,
                    serverName: toolEntry.serverName,
                    toolName: toolEntry.name,
                    arguments: args
                }
            }
            phase = "approval"
            if (perm === "allow") {
                performApprovedStep(true)
            } else {
                status = qsTr("Review the next MCP tool call.")
            }
            return
        }
        let description = snapshot?.id ? workspace.pageControlDescription(action, snapshot.controls) : ""
        let address = ""
        if (action.kind === "navigate" && workspace.isWebUrl(action.value)) {
            address = action.value
            description = qsTr("Open %1 in a new tab").arg(address)
        } else if (action.kind === "switch_tab") {
            const tab = shell.tabMetadata().find(item => item.id === action.target)
            if (tab) {
                address = tab.page
                description = qsTr("Inspect tab “%1” at %2").arg(tab.title || tab.page).arg(tab.page)
            }
        }
        if (!description) {
            stopWith(qsTr("The companion proposed an action it could not verify."))
            return
        }
        const step = { action, description, address }
        const decision = stepDecision(step, runPermissions)
        if (decision === "block") {
            stopWith(qsTr("Browser permissions block this step. %1").arg(description))
            return
        }
        nextAction = step
        phase = "approval"
        if (decision === "allow") {
            performApprovedStep(true, remaining)
        } else {
            highlightProposedStep(action, description)
            status = qsTr("Review the next step.")
        }
    }

    function approve() {
        performApprovedStep(false)
    }

    function performApprovedStep(automatic, remaining = []) {
        if (phase !== "approval" || !nextAction)
            return
        const step = nextAction
        nextAction = null
        if (step.siteReview) {
            const destination = shell.tabPage(taskTab)
            if (automatic || !destination || !shell.canUseTab(taskTab) || destination.revision !== pageRevision
                    || workspace.browserOrigin(destination.url) !== step.address) {
                stopWith(qsTr("The destination tab changed before approval."))
                return
            }
            rememberSite(step.address)
            trace = [...trace, qsTr("Approved site · %1").arg(step.address)]
            inspect()
            return
        }
        if (step.action.kind === "mcp_call" && step.mcp) {
            if (shell.privateWindow || typeof mcpClient === "undefined" || !mcpClient) {
                stopWith(qsTr("MCP tools are unavailable in this window."))
                return
            }
            if (mcpClient.toolPermission(step.mcp.serverId, step.mcp.toolName) === "block") {
                stopWith(qsTr("MCP permissions block “%1”.").arg(step.mcp.toolName))
                return
            }
            phase = "acting"
            status = automatic ? qsTr("Running an automatic MCP tool…") : qsTr("Running the approved MCP tool…")
            pendingAgentMcpCall = {
                generation: generation,
                serverId: step.mcp.serverId,
                toolName: step.mcp.toolName,
                description: step.description,
                automatic: automatic
            }
            mcpClient.callTool(step.mcp.serverId, step.mcp.toolName, step.mcp.arguments || {}, true)
            return
        }
        if (workspace.browserActionDecision(runPermissions, step.action, snapshot?.controls || []) === "block") {
            stopWith(qsTr("Browser permissions block this step. %1").arg(step.description))
            return
        }
        phase = "acting"
        status = automatic ? qsTr("Running an automatic step…") : qsTr("Running the approved step…")
        const page = shell.tabPage(taskTab)
        if (pageRevision !== -1 && (!page || !shell.canUseTab(taskTab) || page.revision !== pageRevision)) {
            stopWith(qsTr("The page changed. Start again to review fresh controls."))
            return
        }
        const action = step.action
        if (action.kind === "navigate" || action.kind === "switch_tab") {
            if (action.kind === "switch_tab" &&
                !shell.tabMetadata().some(tab => tab.id === action.target && tab.page === step.address)) {
                stopWith(qsTr("The destination tab changed before approval."))
                return
            }
            const id = action.kind === "navigate" ? shell.openCompanionPage(step.address) : action.target
            if (id < 0 || !shell.chooseTab(id)) {
                stopWith(qsTr("The requested tab could not be opened."))
                return
            }
            taskTab = id
            if (!automatic)
                rememberSite(step.address)
            stepFinished(step.description, automatic)
            return
        }

        if (action.kind === "go_back") {
            if (!page) {
                stopWith(qsTr("Open a page before going back."))
                return
            }
            shell.chooseTab(taskTab)
            page.goBack()
            stepFinished(step.description, automatic)
            return
        }

        if (!page) {
            stopWith(qsTr("Open a page before operating its controls."))
            return
        }
        shell.chooseTab(taskTab)
        const ticket = generation
        responseDeadline.restart()
        page.runJavaScript(workspace.pageScript(Object.assign({}, action, { automatic }), snapshot.id), 1, function(data) {
            if (ticket !== generation || phase !== "acting")
                return
            responseDeadline.stop()
            if (automatic && data?.reviewRequired) {
                nextAction = Object.assign({}, step, { requiresReview: true })
                phase = "approval"
                highlightProposedStep(step.action, step.description)
                status = qsTr("Review the next step.")
                return
            }
            if (!data?.done) {
                stopWith(data?.error || qsTr("The page did not confirm the action."))
                return
            }
            const stable = shell.tabPage(taskTab) === page && !page.loading && page.revision === pageRevision
            stepFinished(step.description, automatic, stable, remaining)
        })
    }

    function stepFinished(description, automatic = false, stable = false, remaining = []) {
        trace = [...trace, automatic ? qsTr("Automatic · %1").arg(description) : qsTr("Approved · %1").arg(description)]
        loadChecks = 0
        if (automatic && stable && remaining.length && trace.length < actionLimit) {
            propose(remaining[0], remaining.slice(1))
            return
        }
        settle.schedule(stable)
    }

    function operateNote(answer, table) {
        const text = answer.trim()
        if (text && !/^(?:ok(?:ay)?|done|finished|completed|all done|task (?:complete|completed|done))[.!\s]*$/i.test(text))
            return text
        const origin = snapshot?.id ? workspace.browserOrigin(snapshot.url) : ""
        const note = origin ? qsTr("Inspected %1.").arg(origin) : qsTr("The browsing task ended.")
        if (table?.rows?.length)
            return note + " " + qsTr("The companion returned a table with %1 rows. Check the entries against their sources.").arg(table.rows.length)
        return note + " " + qsTr("The companion reported no specific finding. The outcome is unverified.")
    }

    function complete(answer, table = {}, outcome = "finished") {
        recordRun(outcome, answer + workspace.tableText(table))
        resultText = answer
        const reply = table?.rows?.length ? { role: "assistant", text: answer, table } : { role: "assistant", text: answer }
        conversation = [...conversation, { role: "user", text: goal }, reply]
        traceHasReply = mode === "operate"
        earlierTableExpanded = false
        draftTimer.stop()
        const id = shell.privateWindow ? "" : chatHistory.appendExchange(chatId, goal, answer, prompt.text, table)
        if (id) {
            if (runMemoryOwner || workspace.selectedCompanion)
                chatHistory.setCompanion(id, runMemoryOwner || workspace.selectedCompanion)
            chatHistory.setProvider(id, runProvider || activeProviderId())
            chatId = id
            chatHistory.select(id)
            chatTitle = chatHistory.chat(id).title
        }
        stopWith("")
        if (!shell.privateWindow && !id)
            status = qsTr("Could not save this chat to the profile.")
    }

    Connections {
        target: delegations
        function onSettled(owner, outcome, message, steps, saved, table) {
            if (pane.phase !== "delegated" || pane.chatId !== owner)
                return
            pane.trace = steps
            if (outcome === "finished") {
                pane.resultText = message
                const reply = table?.rows?.length ? { role: "assistant", text: message, table }
                    : { role: "assistant", text: message }
                pane.conversation = saved ? chatHistory.chat(owner).turns : [...pane.conversation,
                    { role: "user", text: pane.goal }, reply]
                pane.earlierTableExpanded = false
                pane.stopWith("")
                if (!saved && !pane.shell.privateWindow)
                    pane.status = qsTr("Could not save this chat to the profile.")
            } else if (outcome === "blocked") {
                pane.stopWith(message, false)
            } else {
                pane.phase = "idle"
                pane.status = message
            }
        }
    }

    Timer {
        id: sourceDeadline
        interval: 8000
        onTriggered: {
            pane.sourceGeneration++
            pane.sourceTab = -1
            pane.sourceMessage = qsTr("The selected tab did not respond.")
        }
    }
    Timer {
        id: settle
        function schedule(fast = false) {
            interval = fast ? 60 : 350
            restart()
        }
        onTriggered: pane.phase === "context" ? pane.inspectVisiblePages() : pane.inspect()
    }
    Timer {
        id: responseDeadline
        interval: 12000
        onTriggered: {
            pane.generation++
            pane.stopWith(qsTr("The page did not respond. Check the tab before retrying."))
        }
    }
    Connections {
        target: researchGroup
        function onChanged() {
            if (pane.phase === "research" && researchGroup.completedCount === 1)
                pane.status = qsTr("One research worker has returned. Waiting for the other…")
        }
        function onFailed(message) {
            if (pane.phase === "research")
                pane.stopWith(message)
        }
        function onReady(reports) {
            if (pane.phase !== "research")
                return
            pane.phase = "thinking"
            pane.status = qsTr("Comparing the research reports…")
            const modelOpts = pane.activeModelOptions(pane.runProvider)
            backend.askWithContext({
                question: ("Synthesize the supplied research reports for this task. "
                    + "Cite direct sources, distinguish uncertainty and note any failed searches.\n\n" + pane.goal),
                usage_chat: pane.chatId,
                usage_category: "research",
                provider: modelOpts.provider || pane.activeProviderId(),
                model: modelOpts.model || "",
                effort: modelOpts.effort || "",
                sources: [...reports, ...pane.runSources],
                result_table: true,
                page: pane.snapshot?.url || "",
                content: pane.snapshot?.text || "",
                previous_turns: pane.previousTurns(),
                user_instructions: pane.runInstructions,
                user_memory: pane.runMemory
            })
        }
    }

    Connections {
        target: backend
        function onCompleted() {
            if (pane.phase !== "thinking")
                return
            if (!backend.succeeded) {
                // Preserve an explicit end-of-task signal with a missing note
                // without reporting a successful run or retrying any actions.
                if (pane.mode === "operate" && backend.action.kind === "done") {
                    pane.sendingFollowups = false
                    pane.complete(pane.operateNote("", backend.resultTable), backend.resultTable, "blocked")
                    return
                }
                pane.stopWith(backend.answer)
                return
            }
            if (pane.mode === "auto" && pane.routeAutomaticReply())
                return
            if (pane.mode !== "operate" || backend.action.kind === "done") {
                if (pane.mode !== "operate") {
                    pane.suggestedUrl = String(backend.proposal)
                    pane.suggestedFind = pane.pageRevision >= 0 ? backend.findText : ""
                }
                let finalTable = backend.resultTable
                if (pane.mode === "operate" && (!finalTable || !finalTable.rows || finalTable.rows.length === 0)
                        && typeof taskScratchpad !== "undefined" && taskScratchpad
                        && taskScratchpad.itemCount(pane.chatId || "active") >= 2) {
                    finalTable = taskScratchpad.toResultTable(pane.chatId || "active", "")
                }
                pane.complete(pane.mode === "operate" ? pane.operateNote(backend.answer, finalTable) : backend.answer, finalTable)
                return
            }
            if (pane.trace.length >= pane.actionLimit) {
                pane.complete(qsTr("The approved-step limit was reached. %1").arg(backend.answer))
                return
            }
            if (backend.action.kind === "manual_step" || backend.action.kind === "ask_user") {
                pane.resultText = backend.answer
                pane.pendingUserPrompt = {
                    kind: backend.action.kind,
                    message: backend.answer.slice(0, 600)
                }
                pane.phase = "waiting_user"
                pane.status = backend.action.kind === "manual_step"
                    ? qsTr("Complete this step in the browser tab, then click Continue.")
                    : qsTr("Answer the companion’s question to continue.")
                return
            }
            if (backend.action.kind === "save_item") {
                pane.resultText = backend.answer
                if (typeof taskScratchpad !== "undefined" && taskScratchpad) {
                    const saved = taskScratchpad.addItemFromJson(pane.chatId || "active", backend.action.value || "")
                    if (saved.ok) {
                        pane.trace = [...pane.trace, qsTr("Collected item: %1").arg(saved.title)]
                    } else {
                        pane.operateFeedback = [...pane.operateFeedback.slice(-5), {
                            request: "save_item",
                            reply: saved.error || "Invalid JSON item payload",
                            continued: true
                        }]
                        pane.trace = [...pane.trace, qsTr("Skipped invalid collected item")]
                    }
                }
                pane.askModel(pane.snapshot || { url: "", text: "", controls: [] })
                return
            }
            pane.resultText = backend.answer
            pane.propose(backend.action, backend.batchedActions)
        }
    }

    Connections {
        target: typeof modelPrefs !== "undefined" ? modelPrefs : null
        function onChanged() { pane.modelPrefsRevision++ }
    }
    Connections {
        target: typeof agentProviders !== "undefined" ? agentProviders : null
        function onChanged() { pane.modelPrefsRevision++ }
    }
    Connections {
        target: typeof companionExtras !== "undefined" ? companionExtras : null
        function onChanged() { pane.companionExtrasRevision++ }
    }
    Connections {
        target: typeof taskScratchpad !== "undefined" ? taskScratchpad : null
        function onChanged() { pane.scratchpadRevision++ }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: pane.width < 380 ? 10 : 16
        anchors.leftMargin: Math.max(pane.width < 380 ? 10 : 16, (pane.width - 900) / 2)
        anchors.rightMargin: anchors.leftMargin
        spacing: 9

        RowLayout {
            Layout.fillWidth: true
            Rectangle {
                objectName: "companionAvatarBadge"
                visible: Boolean(pane.companionProfile.badge)
                implicitWidth: 28
                implicitHeight: 28
                radius: 14
                color: pane.companionProfile.color || theme.accent
                Label {
                    anchors.centerIn: parent
                    text: pane.companionProfile.badge || ""
                    textFormat: Text.PlainText
                    color: "#ffffff"
                    font.pixelSize: 12
                    font.bold: true
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 0
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: workspace.selectedCompanion || qsTr("Companion")
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    font.pixelSize: pane.width < 380 ? 17 : 20
                    font.weight: Font.DemiBold
                }
                ToolButton {
                    objectName: "switchProviderButton"
                    Layout.preferredHeight: 28
                    Layout.maximumWidth: parent.width
                    leftPadding: 0
                    font.pixelSize: 13
                    text: shell.setupDeferred ? qsTr("Set up AI")
                        : qsTr("%1 ▾").arg(pane.providerShortName(pane.activeProviderId()))
                    Accessible.name: qsTr("Switch AI provider")
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    enabled: !pane.running
                    onClicked: shell.navigate("waypoint://settings/providers")
                }
            }
            ToolButton {
                objectName: "toggleDashboard"
                implicitWidth: pane.captureActive ? 87 : pane.width < 390 ? 32 : 97
                ToolTip.visible: hovered
                ToolTip.text: Accessible.name
                visible: !shell.privateWindow
                text: pane.captureActive ? (meetings.state === "recording" ? "● " + meetingPanel.clock : meetingPanel.status)
                    : pane.width < 390 ? "⊞" : qsTr("Dashboard")
                font.pixelSize: !pane.captureActive && pane.width < 390 ? 19 : 13
                Accessible.name: pane.dashboardExpanded ? qsTr("Hide dashboard") : qsTr("Show dashboard")
                highlighted: pane.dashboardExpanded
                onClicked: pane.dashboardExpanded = !pane.dashboardExpanded
            }
            ToolButton {
                objectName: "newCompanionChat"
                implicitWidth: 32
                text: "+"
                Accessible.name: qsTr("New chat")
                enabled: pane.canSwitchChat
                onClicked: pane.startNewChat()
            }
            ToolButton {
                objectName: "companionMenuButton"
                implicitWidth: 32
                text: "⋯"
                Accessible.name: qsTr("Companion menu")
                onClicked: companionMenu.open()
                Menu {
                    id: companionMenu
                    MenuItem {
                        objectName: "floatDashboard"
                        visible: !shell.privateWindow
                        text: shell.floatingDashboard ? qsTr("Close floating dashboard") : qsTr("Float dashboard")
                        onTriggered: shell.toggleFloatingDashboard()
                    }
                    MenuItem {
                        text: qsTr("Chat history")
                        visible: !shell.privateWindow
                        onTriggered: shell.openChats()
                    }
                    MenuItem { text: qsTr("Instructions"); onTriggered: instructionsDialog.open() }
                    MenuItem {
                        text: qsTr("Memory")
                        visible: !shell.privateWindow
                        onTriggered: shell.openMemory()
                    }
                    MenuItem {
                        objectName: "saveSelectedMemory"
                        text: qsTr("Save selected text to memory")
                        visible: !shell.privateWindow
                        enabled: Boolean(transcript.selectedText.trim())
                        onTriggered: shell.openMemory(transcript.selectedText)
                    }
                    MenuItem {
                        text: qsTr("Skills")
                        visible: !shell.privateWindow
                        onTriggered: shell.openSkills()
                    }
                    MenuItem {
                        text: qsTr("Dictate")
                        enabled: !pane.running && !shell.privateWindow && meetings.state === "idle"
                        onTriggered: shell.dictateToCompanion()
                    }
                    MenuItem {
                        text: qsTr("Sources")
                        onTriggered: sourceDialog.open()
                    }
                    MenuItem {
                        text: qsTr("Switch companion")
                        enabled: !pane.running && !shell.privateWindow
                        onTriggered: companionDialog.open()
                    }
                    MenuItem {
                        text: qsTr("Export result to Downloads")
                        enabled: !pane.running && Boolean(pane.resultText)
                        onTriggered: pane.exportResult(false)
                    }
                    MenuItem {
                        text: qsTr("Export PDF")
                        enabled: !pane.running && Boolean(pane.resultText)
                        onTriggered: pane.exportResult(true)
                    }
                    MenuItem {
                        text: qsTr("Schedule as research")
                        enabled: !pane.running && Boolean(pane.workflowGoal) && !shell.privateWindow
                        onTriggered: shell.scheduleResearch(pane.workflowGoal)
                    }
                    MenuItem {
                        objectName: "saveChatAsSkill"
                        text: qsTr("Save as skill")
                        enabled: !pane.running && Boolean(pane.workflowGoal) && !shell.privateWindow
                        onTriggered: shell.openSkills({
                            title: pane.workflowGoal.split("\n")[0].slice(0, 100),
                            goal: pane.workflowGoal, mode: pane.workflowMode || (prompt.text.trim()
                                ? modePicker.currentValue : pane.requestMode),
                            scope: workspace.selectedCompanion
                        })
                    }
                    MenuItem {
                        objectName: "openChatTokenUsage"
                        text: qsTr("This chat’s usage")
                        visible: !shell.privateWindow
                        enabled: Boolean(pane.chatId)
                        onTriggered: shell.openUsage(pane.chatId)
                    }
                    MenuItem {
                        objectName: "openBrowserActionPermissions"
                        text: qsTr("Browser permissions")
                        onTriggered: shell.openBrowserPermissions(pane.running)
                    }
                    MenuItem {
                        objectName: "openModelPickerMenu"
                        text: qsTr("Model and reasoning…")
                        onTriggered: pane.openModelPicker(true)
                    }
                }
            }
            ToolButton { implicitWidth: 32; text: "×"; Accessible.name: qsTr("Hide companion"); onClicked: shell.toggleCompanion() }
        }

        CalendarReminder {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            shell: pane.shell
            expanded: pane.dashboardExpanded && !pane.captureActive
        }
        MeetingPanel {
            id: meetingPanel
            objectName: "compactDashboard"
            visible: pane.dashboardExpanded && !shell.privateWindow
            compact: true
            recorder: meetings
            Layout.fillWidth: true
            onShowMeeting: id => pane.shell.openDashboardMeeting(id)
            onSetupRequested: pane.shell.setupRecording()
        }

        RowLayout {
            visible: meetingPanel.visible
            Layout.fillWidth: true
            ToolButton {
                objectName: "compactFloatDashboard"
                Layout.fillWidth: true
                text: pane.shell.floatingDashboard ? qsTr("Close floating dashboard") : qsTr("Float dashboard")
                onClicked: pane.shell.toggleFloatingDashboard()
            }
            ToolButton {
                objectName: "compactAgentMatches"
                visible: routineScheduler.pendingCount > 0
                text: qsTr("Review (%1)").arg(routineScheduler.pendingCount)
                Accessible.name: qsTr("Review agent suggestions (%1)").arg(routineScheduler.pendingCount)
                onClicked: pane.shell.reviewAgentMatches()
            }
        }

        RowLayout {
            visible: Boolean(chatHeading.text) || expandReplies.visible
            Layout.fillWidth: true
            Label {
                id: chatHeading
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: pane.running ? pane.goal : pane.chatTitle
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.weight: Font.Medium
            }
            ToolButton {
                id: expandReplies
                objectName: "expandChatReplies"
                visible: pane.hasLongReplies && !pane.running
                text: pane.expandedReplies ? qsTr("Collapse replies") : qsTr("Show full replies")
                onClicked: {
                    pane.expandedReplies = !pane.expandedReplies
                    transcriptScroll.restore(pane.expandedReplies ? 0 : 1)
                }
            }
        }

        RowLayout {
            objectName: "operateTaskBar"
            visible: pane.operating
            Layout.fillWidth: true
            spacing: 2
            ToolButton {
                objectName: "operateTaskPermissions"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                highlighted: pane.automaticSteps
                text: pane.automaticSteps ? qsTr("Auto steps on") : qsTr("Review steps")
                Accessible.name: text + " · " + qsTr("Browser permissions")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("See the actions and sites allowed for this task.")
                onClicked: shell.openBrowserPermissions(true)
            }
            ToolButton {
                objectName: "takeOverTask"
                text: qsTr("Take over")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Stop the task and return to its tab.")
                onClicked: pane.takeOver()
            }
            ToolButton {
                objectName: "stopOperateTask"
                text: qsTr("Stop")
                onClicked: pane.cancel()
            }
        }

        ScrollView {
            id: transcriptScroll
            objectName: "companionBodyScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 60
            Layout.preferredHeight: 200
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: transcriptScroll.availableWidth
                spacing: 9

                TextArea {
                    id: transcript
                    objectName: "chatTranscript"
                    Layout.fillWidth: true
                    // Material derives negative padding from a missing background.
                    topPadding: 4
                    bottomPadding: 4
                    readOnly: true
                    selectByMouse: true
                    persistentSelection: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    background: null
                    text: {
                        const turns = pane.displayedTurns.slice()
                        if (pane.phase === "delegated" && browserTeam) {
                            if (browserTeam.phase === "approval" || browserTeam.phase === "revising") {
                                turns.push(browserTeam.planText())
                            } else {
                                turns.push(...browserTeam.progress.map(entry => entry.name + " · " + entry.status))
                            }
                        } else {
                            const steps = pane.trace.map((step, index) => (index + 1) + ". " + step)
                            // Leave the finding visible below the steps when scrolled to the end.
                            if (pane.traceHasReply && turns.length)
                                turns.splice(turns.length - 1, 0, ...steps)
                            else
                                turns.push(...steps)
                            if (pane.running && pane.resultText)
                                turns.push(pane.resultText)
                        }
                        return turns.join("\n\n") || (pane.running ? ""
                            : qsTr("Ask a question, research a topic, or give the companion a task on the current page."))
                    }
                }

                Frame {
                    id: starterWorkflowsCard
                    objectName: "starterWorkflowsCard"
                    Layout.fillWidth: true
                    visible: pane.conversation.length === 0 && !pane.running && !pane.resultText
                    padding: 8
                    ColumnLayout {
                        width: parent.width
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Quick workflows")
                            font.weight: Font.DemiBold
                            font.pixelSize: 12
                            opacity: 0.8
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            Repeater {
                                model: pane.quickWorkflows
                                delegate: ToolButton {
                                    required property int index
                                    required property var modelData
                                    objectName: "quickWorkflow-" + index
                                    text: modelData.title.replace(/&/g, "&&")
                                    width: Math.min(implicitWidth, parent.width)
                                    onClicked: pane.loadWorkflow(modelData)
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    objectName: "earlierTableToggleRow"
                    Layout.fillWidth: true
                    visible: !pane.running && pane.conversationTables.length > 0 && !pane.latestTurnHasTable
                    ToolButton {
                        objectName: "toggleEarlierTableButton"
                        text: pane.earlierTableExpanded
                            ? qsTr("Hide earlier table ▴")
                            : qsTr("Show earlier table (%1) ▾").arg(pane.conversationTables[Math.max(0, tableChoice.currentIndex)]?.title || qsTr("Comparison table"))
                        font.pixelSize: 12
                        topPadding: 3
                        bottomPadding: 3
                        leftPadding: 8
                        rightPadding: 8
                        implicitHeight: 28
                        onClicked: pane.earlierTableExpanded = !pane.earlierTableExpanded
                    }
                    Item { Layout.fillWidth: true }
                }

                ComboBox {
                    id: tableChoice
                    Layout.fillWidth: true
                    visible: pane.tableCardVisible && pane.conversationTables.length > 1
                    model: pane.conversationTables.map(table => table.title || qsTr("Comparison table"))
                }

                ResultTableCard {
                    objectName: "companionResultTable"
                    Layout.fillWidth: true
                    shell: pane.shell
                    persistable: !pane.shell.privateWindow && Boolean(pane.chatId)
                    table: pane.tableCardVisible ? pane.conversationTables[Math.max(0, tableChoice.currentIndex)] || null : null
                    onExportStatus: message => pane.status = message
                    onOpenUrls: urls => pane.openComparisonTabs(urls)
                    onTableEdited: updatedTable => {
                        const entry = pane.conversationTableEntries[Math.max(0, tableChoice.currentIndex)]
                        if (!entry || entry.turnIndex < 0 || entry.turnIndex >= pane.conversation.length)
                            return
                        const updated = pane.conversation.slice()
                        updated[entry.turnIndex] = Object.assign({}, updated[entry.turnIndex], { table: updatedTable })
                        pane.conversation = updated
                        if (!pane.shell.privateWindow && pane.chatId)
                            chatHistory.updateTurnTable(pane.chatId, entry.turnIndex, updatedTable)
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: !pane.running && Boolean(pane.resultText)
                    ToolButton {
                        objectName: "copyChatResult"
                        text: qsTr("Copy result")
                        font.pixelSize: 12
                        topPadding: 3
                        bottomPadding: 3
                        leftPadding: 8
                        rightPadding: 8
                        implicitHeight: 28
                        onClicked: workspace.copy(pane.resultText + workspace.tableText(pane.replyTable))
                    }
                    ToolButton {
                        objectName: "saveReport"
                        visible: !shell.privateWindow
                        text: qsTr("Save report")
                        font.pixelSize: 12
                        topPadding: 3
                        bottomPadding: 3
                        leftPadding: 8
                        rightPadding: 8
                        implicitHeight: 28
                        onClicked: {
                            workspace.saveReport(pane.goal, pane.resultText, pane.chatId, pane.replyTable)
                            pane.status = qsTr("Saved to Reports.")
                        }
                    }
                    ToolButton {
                        objectName: "exportCompanionSlides"
                        text: qsTr("Export slides")
                        font.pixelSize: 12
                        topPadding: 3
                        bottomPadding: 3
                        leftPadding: 8
                        rightPadding: 8
                        implicitHeight: 28
                        onClicked: {
                            const path = workspace.exportReportSlides(pane.goal, pane.resultText, pane.replyTable)
                            pane.status = path ? qsTr("Exported to %1").arg(path) : qsTr("Could not export the report.")
                        }
                    }
                }

                Flow {
                    objectName: "followupSuggestionsRow"
                    Layout.fillWidth: true
                    spacing: 4
                    visible: !pane.running && pane.suggestedFollowups.length > 0
                    Repeater {
                        model: pane.suggestedFollowups
                        delegate: ToolButton {
                            id: chipBtn
                            required property int index
                            required property var modelData
                            objectName: "followupChip-" + index
                            text: modelData.label
                            font.pixelSize: 12
                            topPadding: 3
                            bottomPadding: 3
                            leftPadding: 10
                            rightPadding: 10
                            implicitHeight: 28
                            background: Rectangle {
                                radius: 14
                                color: chipBtn.down
                                    ? Qt.alpha(theme.accent, 0.16)
                                    : (chipBtn.hovered ? Qt.alpha(theme.accent, 0.08) : "transparent")
                                border.color: pane.shell.edge
                                border.width: 1
                            }
                            onClicked: {
                                prompt.text = modelData.prompt
                                pane.workflowMode = modelData.mode || "ask"
                                prompt.forceActiveFocus()
                            }
                        }
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: !pane.running && Boolean(pane.suggestedUrl || pane.suggestedFind)
                    ToolButton {
                        visible: Boolean(pane.suggestedUrl)
                        text: qsTr("Open suggested page")
                        font.pixelSize: 12
                        topPadding: 3
                        bottomPadding: 3
                        leftPadding: 8
                        rightPadding: 8
                        implicitHeight: 28
                        onClicked: {
                            if (shell.openCompanionPage(pane.suggestedUrl) >= 0)
                                pane.suggestedUrl = ""
                        }
                    }
                    ToolButton {
                        visible: Boolean(pane.suggestedFind)
                        text: qsTr("Find on page")
                        font.pixelSize: 12
                        topPadding: 3
                        bottomPadding: 3
                        leftPadding: 8
                        rightPadding: 8
                        implicitHeight: 28
                        onClicked: {
                            const page = shell.tabPage(pane.taskTab)
                            if (!page || page.revision !== pane.pageRevision) {
                                pane.status = qsTr("The page has changed. Ask again for the current page.")
                                return
                            }
                            shell.chooseTab(pane.taskTab)
                            page.findText(pane.suggestedFind)
                            pane.suggestedFind = ""
                        }
                    }
                }

                Frame {
                    id: progressBanner
                    objectName: "companionProgressBanner"
                    Layout.fillWidth: true
                    visible: pane.activeProgressVisible
                    padding: 10
                    background: Rectangle {
                        radius: 8
                        color: Qt.alpha(theme.accent, 0.08)
                        border.color: Qt.alpha(theme.accent, 0.35)
                    }
                    ColumnLayout {
                        width: parent.width
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            BusyIndicator {
                                Layout.preferredWidth: 16
                                Layout.preferredHeight: 16
                                running: progressBanner.visible
                                padding: 0
                            }
                            Label {
                                id: progressStageLabel
                                objectName: "companionProgressStage"
                                Layout.fillWidth: true
                                text: pane.activeProgressStage
                                textFormat: Text.PlainText
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Label {
                                id: progressElapsedLabel
                                objectName: "companionProgressElapsed"
                                visible: pane.activeElapsedSeconds > 0
                                text: pane.formatElapsed(pane.activeElapsedSeconds)
                                textFormat: Text.PlainText
                                opacity: 0.75
                                font.pixelSize: 12
                            }
                        }
                        Label {
                            id: progressDetailLabel
                            objectName: "companionProgressDetail"
                            Layout.fillWidth: true
                            visible: Boolean(text)
                            text: pane.activeProgressDetail
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            opacity: 0.85
                            font.pixelSize: 12
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: !pane.activeProgressVisible && Boolean(statusLabel.text)
                    Label {
                        id: statusLabel
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: pane.phase === "delegated" ? browserTeam?.status || "" : pane.status
                    }
                    Button {
                        objectName: "retryCompanionButton"
                        visible: !pane.running && Boolean(pane.lastFailedGoal)
                        enabled: pane.ready && pane.sourcesReady
                        text: qsTr("Retry")
                        onClicked: {
                            const retryGoal = pane.lastFailedGoal
                            const retryMode = pane.lastFailedMode || "auto"
                            pane.lastFailedGoal = ""
                            pane.lastFailedMode = ""
                            prompt.text = retryGoal
                            pane.start(retryMode)
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: pane.phase === "delegated" && Boolean(text)
                    text: browserTeam?.planSaveError || ""
                    wrapMode: Text.Wrap
                }

                ToolButton {
                    objectName: "reviewSavedDelegation"
                    visible: !pane.running && Boolean(pane.savedPlan)
                    enabled: pane.ready && pane.sourcesReady
                    text: qsTr("Review saved plan")
                    font.pixelSize: 12
                    topPadding: 3
                    bottomPadding: 3
                    leftPadding: 8
                    rightPadding: 8
                    implicitHeight: 28
                    onClicked: pane.reviewSavedPlan(pane.savedPlan.planId)
                }

                Label {
                    visible: pane.phase === "approval"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: pane.nextAction ? qsTr("Review required · %1").arg(pane.nextAction.description) : ""
                    font.weight: Font.DemiBold
                }

                Label {
                    objectName: "pendingSiteScope"
                    visible: pane.phase === "approval" && pane.approvingSite
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Approval adds %1 to this task. Your task permissions will apply there.").arg(pane.pendingOrigin)
                }

                CheckBox {
                    objectName: "useWorkerSiteSignIns"
                    visible: !shell.privateWindow && pane.phase === "delegated" && browserTeam?.phase === "approval"
                    text: qsTr("Use this profile’s site sign-ins")
                    checked: browserTeam?.useSiteSignIns ?? false
                    onToggled: if (browserTeam) browserTeam.useSiteSignIns = checked
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Workers can read signed-in pages on the approved sites for this run.")
                }

                Flow {
                    Layout.fillWidth: true
                    visible: pane.phase === "delegated" && browserTeam?.phase === "approval"
                    spacing: 4
                    Button {
                        objectName: "editDelegatedPlan"
                        text: qsTr("Edit plan")
                        onClicked: planReview.showFor(browserTeam, false)
                    }
                    Button {
                        objectName: "requestDelegatedPlanRevision"
                        text: qsTr("Revise plan with AI")
                        onClicked: planReview.showFor(browserTeam, true)
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: pane.running
                    Button {
                        objectName: "approvePageStep"
                        visible: pane.phase === "approval"
                        highlighted: true
                        text: pane.approvingSite ? qsTr("Approve site") : qsTr("Approve step")
                        onClicked: pane.approve()
                    }
                    Button {
                        objectName: "allowAutonomousStepButton"
                        visible: pane.phase === "approval" && Boolean(pane.nextAction?.action)
                            && !pane.nextAction.mcp && !pane.nextAction.requiresReview
                            && pane.stepDecision(pane.nextAction, pane.runPermissions) === "ask"
                            && pane.stepDecision(pane.nextAction, workspace.autonomousPermissions(pane.runPermissions, false)) === "allow"
                        text: qsTr("Allow safe steps")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Review sites and actions before turning on automatic steps for this task.")
                        onClicked: shell.openBrowserPermissions(true, true)
                    }
                    Button {
                        objectName: "startBrowserWorkers"
                        visible: pane.phase === "delegated" && browserTeam?.phase === "approval"
                        text: qsTr("Start workers")
                        onClicked: browserTeam?.acceptPlan()
                    }
                    Button {
                        objectName: "stopCompanionTask"
                        visible: !pane.operating
                        text: pane.phase === "delegated" && Boolean(browserTeam?.planId) ? qsTr("Pause workers") : qsTr("Stop task")
                        onClicked: pane.cancel()
                    }
                }

                ComboBox {
                    id: workerTabs
                    Layout.fillWidth: true
                    visible: pane.phase === "delegated" && model.length > 0
                    model: (browserTeam?.progress || []).filter(entry => entry.tabId >= 0)
                    textRole: "name"
                    valueRole: "tabId"
                    onActivated: shell.chooseTab(currentValue)
                }

                WorkerRequests {
                    objectName: "chatWorkerRequests"
                    Layout.fillWidth: true
                    shell: pane.shell
                    run: pane.phase === "delegated" ? browserTeam : null
                }

                Frame {
                    id: operateUserPromptCard
                    objectName: "operateUserPromptCard"
                    Layout.fillWidth: true
                    visible: pane.phase === "waiting_user" && Boolean(pane.pendingUserPrompt)
                    padding: 10
                    ColumnLayout {
                        width: parent.width
                        spacing: 8
                        Label {
                            Layout.fillWidth: true
                            text: pane.pendingUserPrompt?.kind === "ask_user"
                                ? qsTr("Question from companion")
                                : qsTr("Your turn in the browser")
                            font.weight: Font.DemiBold
                        }
                        Label {
                            Layout.fillWidth: true
                            text: pane.pendingUserPrompt?.message || ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                        TextField {
                            id: operateUserReplyField
                            objectName: "operateUserReplyField"
                            Layout.fillWidth: true
                            visible: pane.pendingUserPrompt?.kind === "ask_user"
                            placeholderText: qsTr("Type your answer…")
                            selectByMouse: true
                            onAccepted: {
                                const text = operateUserReplyField.text
                                operateUserReplyField.clear()
                                pane.continueAfterUserPrompt(text)
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Button {
                                objectName: "operateContinueButton"
                                text: pane.pendingUserPrompt?.kind === "ask_user" ? qsTr("Send reply") : qsTr("Continue")
                                highlighted: true
                                enabled: pane.pendingUserPrompt?.kind !== "ask_user"
                                    || operateUserReplyField.text.trim().length > 0
                                onClicked: {
                                    const text = operateUserReplyField.text
                                    operateUserReplyField.clear()
                                    pane.continueAfterUserPrompt(text)
                                }
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }
                }

                Frame {
                    id: collectedItemsCard
                    objectName: "collectedItemsCard"
                    Layout.fillWidth: true
                    visible: pane.collectedItems.length > 0
                    padding: 8
                    ColumnLayout {
                        width: parent.width
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Collected items (%1)").arg(pane.collectedItems.length)
                                font.weight: Font.DemiBold
                            }
                            Button {
                                objectName: "exportCollectedIcs"
                                visible: pane.collectedEventCount > 0 && typeof taskScratchpad !== "undefined" && Boolean(taskScratchpad)
                                text: qsTr("Export .ics")
                                onClicked: {
                                    const res = taskScratchpad.exportIcs(pane.chatId || "active", workspace.downloadDirectory, "")
                                    pane.status = res.ok
                                        ? qsTr("Exported %1 calendar events to %2").arg(res.eventCount).arg(res.path)
                                        : (res.error || qsTr("Could not export calendar events."))
                                }
                            }
                            ToolButton {
                                text: pane.collectedItemsExpanded ? qsTr("Hide") : qsTr("Show")
                                onClicked: pane.collectedItemsExpanded = !pane.collectedItemsExpanded
                            }
                            ToolButton {
                                text: qsTr("Clear")
                                onClicked: if (typeof taskScratchpad !== "undefined" && taskScratchpad) taskScratchpad.clearChat(pane.chatId || "active")
                            }
                        }
                        ScrollView {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(contentHeight, 140)
                            contentWidth: availableWidth
                            clip: true
                            visible: pane.collectedItemsExpanded
                            ColumnLayout {
                                width: parent.width
                                spacing: 4
                                Repeater {
                                    model: pane.collectedItems
                                    delegate: RowLayout {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 6
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 1
                                            Label {
                                                Layout.fillWidth: true
                                                text: modelData.title || ""
                                                textFormat: Text.PlainText
                                                font.weight: Font.Medium
                                                elide: Text.ElideRight
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                visible: Boolean(pane.summarizeFields(modelData.fields))
                                                text: pane.summarizeFields(modelData.fields)
                                                textFormat: Text.PlainText
                                                elide: Text.ElideRight
                                                opacity: 0.75
                                                font.pixelSize: 12
                                            }
                                        }
                                        ToolButton {
                                            visible: modelData.category === "event"
                                                && typeof taskScratchpad !== "undefined" && Boolean(taskScratchpad)
                                                && String(taskScratchpad.googleCalendarEventUrl(modelData)) !== ""
                                            text: qsTr("Add to Calendar")
                                            onClicked: {
                                                const gcalUrl = taskScratchpad.googleCalendarEventUrl(modelData)
                                                if (String(gcalUrl))
                                                    pane.shell.openTab(gcalUrl, true, null)
                                            }
                                        }
                                        ToolButton {
                                            visible: Boolean(modelData.url)
                                            text: qsTr("Open")
                                            onClicked: pane.shell.openTab(modelData.url, true, null)
                                        }
                                        ToolButton {
                                            text: "×"
                                            Accessible.name: qsTr("Remove collected item")
                                            onClicked: if (typeof taskScratchpad !== "undefined" && taskScratchpad) taskScratchpad.removeItem(pane.chatId || "active", modelData.id)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 82)
                    contentWidth: availableWidth
                    clip: true
                    visible: pane.followups.length > 0
                    ColumnLayout {
                        width: parent.width
                        spacing: 0
                        Repeater {
                            model: pane.followups
                            delegate: RowLayout {
                                required property int index
                                required property var modelData
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.text.replace(/\s+/g, " ")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    ToolTip.visible: mouse.hovered
                                    ToolTip.text: modelData.text.slice(0, 180)
                                    HoverHandler { id: mouse }
                                }
                                ToolButton {
                                    objectName: "runQueuedMessage-" + index
                                    text: pane.running ? qsTr("Steer") : qsTr("Run next")
                                    onClicked: pane.steer(index)
                                }
                                ToolButton {
                                    objectName: "editFollowup"
                                    text: qsTr("Edit")
                                    enabled: !prompt.text.trim()
                                    onClicked: pane.editFollowup(index)
                                }
                                ToolButton {
                                    text: "×"
                                    Accessible.name: qsTr("Remove queued message")
                                    onClicked: pane.replaceFollowups(
                                        pane.followups.filter((entry, position) => position !== index), prompt.text)
                                }
                            }
                        }
                    }
                }
            }
            property real pendingFraction: -1
            function fraction() {
                if (pendingFraction >= 0)
                    return pendingFraction
                const range = contentHeight - availableHeight
                return range > 0 ? Math.max(0, Math.min(1, contentItem.contentY / range)) : 1
            }
            function restore(value) {
                pendingFraction = value
                settleReading.restart()
                Qt.callLater(transcriptScroll.scrollToLatestReply)
            }
            Timer {
                id: settleReading
                interval: 120
                onTriggered: {
                    if (transcriptScroll.visible) {
                        transcriptScroll.scrollToLatestReply()
                        transcriptScroll.pendingFraction = -1
                    }
                }
            }
            onVisibleChanged: if (visible && pendingFraction >= 0) settleReading.restart()
            function scrollToLatestReply() {
                const flickable = transcriptScroll?.contentItem
                if (flickable) {
                    const target = !pane.running && !pane.followups.length && pendingFraction >= 0 ? pendingFraction : 1
                    flickable.contentY = target * Math.max(0, transcriptScroll.contentHeight - transcriptScroll.availableHeight)
                }
            }
            onContentHeightChanged: Qt.callLater(transcriptScroll.scrollToLatestReply)
            onAvailableHeightChanged: {
                if (pane.followups.length)
                    Qt.callLater(transcriptScroll.scrollToLatestReply)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: pane.shell.edge
        }

        ColumnLayout {
            id: composerFooter
            objectName: "companionComposerFooter"
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: 6

            ScrollView {
                id: promptScroll
                objectName: "promptScroll"
                Layout.fillWidth: true
                readonly property real minPromptHeight: pane.running ? 48 : 56
                readonly property real maxPromptHeight: Math.min(160, Math.max(minPromptHeight, Math.floor(pane.height * 0.28)))
                readonly property real desiredPromptHeight: Math.ceil(prompt.contentHeight + prompt.topPadding + prompt.bottomPadding + 6)
                Layout.preferredHeight: Math.max(minPromptHeight, Math.min(maxPromptHeight, desiredPromptHeight))
                Layout.maximumHeight: maxPromptHeight
                contentWidth: availableWidth
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical.policy: desiredPromptHeight > maxPromptHeight ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff

                TextArea {
                    id: prompt
                    objectName: "prompt"
                    width: promptScroll.availableWidth
                    placeholderText: pane.running ? qsTr("Write a follow-up") : qsTr("What should the companion do?")
                    wrapMode: TextArea.Wrap
                    textFormat: TextEdit.PlainText
                    selectByMouse: true
                    onTextChanged: {
                        if (length > 4000)
                            remove(4000, length)
                        if (!pane.loadingChat && !shell.privateWindow)
                            draftTimer.restart()
                    }
                    Keys.onReturnPressed: function(event) {
                        if (event.modifiers === Qt.NoModifier && mentions.select()) {
                            event.accepted = true
                        } else if (event.modifiers & Qt.ShiftModifier) {
                            event.accepted = false
                        } else if (text.trim()) {
                            const priority = Boolean(event.modifiers & Qt.ControlModifier)
                            if (pane.running || (priority && pane.followups.length))
                                pane.queueFollowup(priority)
                            else
                                pane.sendDraft()
                        } else if (pane.followups.length) {
                            pane.steer(0)
                        } else {
                            event.accepted = false
                        }
                    }
                    Keys.onUpPressed: event => event.accepted = event.modifiers === Qt.NoModifier && mentions.moveSelection(-1)
                    Keys.onDownPressed: event => event.accepted = event.modifiers === Qt.NoModifier && mentions.moveSelection(1)
                    Keys.onEscapePressed: event => event.accepted = mentions.dismiss()
                }
            }

            MentionPicker {
                id: mentions
                composer: prompt
                enabled: pane.sourcesReady
                lookup: query => pane.mentionChoices(query)
                onChosen: (entry, token) => pane.attachMention(entry, token)
            }

            Label {
                Layout.fillWidth: true
                visible: pane.mentionFeedback && Boolean(text)
                text: pane.sourceMessage
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }

            ComboBox {
                objectName: "slashSkills"
                Layout.fillWidth: true
                visible: pane.matchingSkills.length > 0
                model: pane.matchingSkills
                textRole: "title"
                Accessible.name: qsTr("Matching skills")
                onActivated: pane.loadWorkflow(pane.matchingSkills[currentIndex])
            }

            PageContextControl {
                id: includePage
                Layout.fillWidth: true
                checked: !shell.privateWindow
                operating: (pane.workflowMode || (pane.running ? pane.requestMode : modePicker.currentValue)) === "operate"
                pages: {
                    const visible = shell.visiblePageContext()
                    return operating ? visible.filter(page => page.id === shell.activeTabId) : visible
                }
            }

            CheckBox {
                id: includeMemory
                objectName: "includeSavedMemory"
                visible: !shell.privateWindow && pane.memoryAvailable && !pane.hasWorkspaceContext
                checked: !shell.privateWindow
                text: qsTr("Use saved memory")
            }

            Flow {
                Layout.fillWidth: true
                spacing: 4
                ToolButton {
                    objectName: "attachSources"
                    Accessible.name: qsTr("Attach sources")
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    implicitWidth: pane.width < 380 ? 42 : implicitContentWidth + leftPadding + rightPadding
                    text: pane.width < 380 ? (pane.attachedPages.length ? "+" + pane.attachedPages.length : "+") : pane.attachedPages.length > 0
                        ? qsTr("Sources (%1)").arg(pane.attachedPages.length) : qsTr("Attach sources")
                    onClicked: sourceDialog.open()
                }
                ToolButton {
                    objectName: "attachProjectButton"
                    visible: typeof libraryProjects !== "undefined" && Boolean(libraryProjects) && libraryProjects.projects.length > 0
                    text: qsTr("Project")
                    onClicked: projectAttachMenu.open()
                    Menu {
                        id: projectAttachMenu
                        Repeater {
                            model: typeof libraryProjects !== "undefined" && libraryProjects ? libraryProjects.projects : []
                            delegate: MenuItem {
                                required property var modelData
                                text: modelData.name || ""
                                onTriggered: pane.attachProjectSource(modelData)
                            }
                        }
                    }
                }
                ToolButton {
                    objectName: "runMcpToolButton"
                    visible: typeof mcpClient !== "undefined" && Boolean(mcpClient) && mcpClient.allTools().length > 0
                    text: qsTr("MCP tool")
                    onClicked: {
                        mcpToolChoice.model = mcpClient.allTools()
                        mcpToolArgsField.text = "{}"
                        mcpToolError.text = ""
                        mcpToolDialog.open()
                    }
                }
                ToolButton {
                    objectName: "browserPermissionsButton"
                    text: qsTr("Permissions")
                    onClicked: shell.openBrowserPermissions(pane.running)
                }
                ToolButton {
                    objectName: "modelPickerButton"
                    width: Math.min(implicitWidth, parent.width)
                    text: shell.setupDeferred ? qsTr("Set up AI") : pane.activeModelLabel()
                    onClicked: pane.openModelPicker(true)
                }
                Button {
                    objectName: "queueFollowup"
                    text: qsTr("Queue follow-up")
                    visible: pane.running
                    enabled: Boolean(prompt.text.trim()) && pane.sourcesReady
                    onClicked: pane.queueFollowup()
                }
            }

            RowLayout {
                visible: !pane.running
                Layout.fillWidth: true
                ComboBox {
                    id: modePicker
                    objectName: "companionMode"
                    Layout.minimumWidth: 0
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Companion mode")
                    textRole: "label"
                    valueRole: "mode"
                    model: [
                        { mode: "auto", label: qsTr("Auto") },
                        { mode: "ask", label: qsTr("Ask") },
                        { mode: "operate", label: qsTr("Operate") },
                        { mode: "research", label: qsTr("Research") },
                        { mode: "delegate", label: qsTr("Delegate across tabs") }
                    ]
                    displayText: pane.workflowMode
                        ? (model.find(entry => entry.mode === pane.workflowMode)?.label || currentText) : currentText
                    onActivated: pane.workflowMode = ""
                }
                Button {
                    objectName: pane.workflowMode ? "runLoadedSkill" : "sendCompanionMessage"
                    text: pane.workflowMode ? qsTr("Run workflow") : qsTr("Send")
                    enabled: pane.ready && pane.sourcesReady && Boolean(prompt.text.trim())
                    onClicked: pane.sendDraft()
                }
            }
        }
    }

    PlanReviewDialog {
        id: planReview
        shell: pane.shell
        parent: Overlay.overlay
    }

    Connections {
        target: typeof mcpClient !== "undefined" ? mcpClient : null
        function onToolCallFinished(serverId, toolName, ok, output) {
            if (pane.pendingAgentMcpCall
                    && pane.pendingAgentMcpCall.serverId === serverId
                    && pane.pendingAgentMcpCall.toolName === toolName) {
                const active = pane.pendingAgentMcpCall
                pane.pendingAgentMcpCall = null
                if (active.generation !== pane.generation || pane.phase !== "acting")
                    return
                pane.operateFeedback = [...pane.operateFeedback.slice(-5), {
                    request: "mcp_call:" + toolName,
                    reply: String(output || "").slice(0, 4000),
                    ok: Boolean(ok),
                    continued: true
                }]
                pane.trace = [...pane.trace, ok
                    ? (active.automatic ? qsTr("Automatic · %1").arg(active.description) : active.description)
                    : qsTr("MCP tool failed · %1").arg(toolName)]
                pane.askModel(pane.snapshot || { url: "", text: "", controls: [] })
                return
            }
            if (!pane.pendingMcpAttach)
                return
            pane.pendingMcpAttach = false
            if (!ok) {
                pane.status = output || qsTr("MCP tool failed.")
                return
            }
            pane.attachedPages = [...pane.attachedPages, {
                name: qsTr("MCP: %1").arg(toolName),
                page: "",
                text: String(output || "").slice(0, 6000)
            }]
            pane.status = qsTr("Attached MCP output from “%1”.").arg(toolName)
        }
    }

    property bool pendingMcpAttach: false

    Dialog {
        id: mcpToolDialog
        objectName: "mcpToolDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(460, pane.shell.width - 40)
        title: qsTr("Run reviewed MCP tool")
        ColumnLayout {
            width: parent.width
            spacing: 8
            ComboBox {
                id: mcpToolChoice
                Layout.fillWidth: true
                textRole: "name"
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("JSON arguments (optional)")
                font.pixelSize: 12
                opacity: 0.8
            }
            TextField {
                id: mcpToolArgsField
                Layout.fillWidth: true
                text: "{}"
                placeholderText: "{\"query\": \"...\"}"
            }
            Label {
                id: mcpToolError
                Layout.fillWidth: true
                visible: Boolean(text)
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button { text: qsTr("Cancel"); onClicked: mcpToolDialog.close() }
                Button {
                    text: qsTr("Approve and run")
                    highlighted: true
                    onClicked: {
                        const tools = mcpToolChoice.model || []
                        const selected = tools[mcpToolChoice.currentIndex]
                        if (!selected || typeof mcpClient === "undefined" || !mcpClient)
                            return
                        let parsed = {}
                        const raw = mcpToolArgsField.text.trim()
                        if (raw) {
                            try {
                                parsed = JSON.parse(raw)
                                if (typeof parsed !== "object" || parsed === null || Array.isArray(parsed))
                                    throw new Error("Expected JSON object")
                            } catch (e) {
                                mcpToolError.text = qsTr("Arguments must be a valid JSON object.")
                                return
                            }
                        }
                        pane.pendingMcpAttach = true
                        mcpClient.callTool(selected.serverId, selected.name, parsed, true)
                        mcpToolDialog.close()
                    }
                }
            }
        }
    }

    ModelPickerDialog {
        id: modelPickerDialog
        parent: Overlay.overlay
        shell: pane.shell
        catalog: typeof codexCatalog !== "undefined" ? codexCatalog : null
        prefs: typeof modelPrefs !== "undefined" ? modelPrefs : null
        providers: typeof agentProviders !== "undefined" ? agentProviders : null
        privateWindow: pane.shell.privateWindow
    }

    Dialog {
        id: crossProviderDialog
        objectName: "crossProviderDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(480, Math.max(300, pane.shell.width - 30))
        modal: true
        title: qsTr("Switch AI provider for this chat?")
        ColumnLayout {
            width: parent.width
            spacing: 10
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: qsTr("This conversation started with %1. Continuing with %2 will share earlier messages and page context with %2.")
                    .arg(pane.providerDisplayName(pane.pendingChatProvider))
                    .arg(pane.providerDisplayName(pane.activeProviderId()))
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                Button {
                    objectName: "crossProviderNewChat"
                    Layout.fillWidth: true
                    text: qsTr("Start a new chat with %1").arg(pane.providerDisplayName(pane.activeProviderId()))
                    highlighted: true
                    onClicked: {
                        const req = pane.pendingCrossProviderRequest
                        pane.pendingCrossProviderRequest = null
                        pane.pendingChatProvider = ""
                        crossProviderDialog.close()
                        if (req && pane.openChat("", false)) {
                            pane.clearPrompt()
                            pane.startRequest(req)
                        }
                    }
                }
                Button {
                    objectName: "crossProviderContinue"
                    Layout.fillWidth: true
                    text: qsTr("Continue this chat with %1").arg(pane.providerDisplayName(pane.activeProviderId()))
                    onClicked: {
                        const req = pane.pendingCrossProviderRequest
                        pane.pendingCrossProviderRequest = null
                        pane.pendingChatProvider = ""
                        crossProviderDialog.close()
                        if (req) {
                            if (pane.chatId)
                                chatHistory.setProvider(pane.chatId, pane.activeProviderId())
                            pane.clearPrompt()
                            pane.startRequest(req)
                        }
                    }
                }
                Button {
                    objectName: "crossProviderSwitchBack"
                    Layout.fillWidth: true
                    text: qsTr("Switch back to %1").arg(pane.providerDisplayName(pane.pendingChatProvider))
                    onClicked: {
                        const prev = pane.pendingChatProvider
                        pane.pendingCrossProviderRequest = null
                        pane.pendingChatProvider = ""
                        crossProviderDialog.close()
                        if (typeof agentProviders !== "undefined" && agentProviders && prev)
                            agentProviders.setActiveProvider(prev)
                    }
                }
            }
        }
    }

    Dialog {
        id: sourceDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(490, shell.width - 30)
        modal: true
        title: qsTr("Sources")
        standardButtons: Dialog.Close
        onClosed: filePicker.cancel()
        onOpened: {
            pane.sourceTabs = shell.tabMetadata()
            pane.sourceMessage = ""
        }
        ColumnLayout {
            width: parent.width
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Attach a page excerpt or the text selected in that tab.")
            }
            RowLayout {
                Layout.fillWidth: true
                ComboBox {
                    id: sourceSelection
                    Layout.fillWidth: true
                    textRole: "title"
                    valueRole: "id"
                    model: pane.sourceTabs.map(entry => ({
                        id: entry.id, title: entry.title || entry.page
                    }))
                }
                Button {
                    text: qsTr("Attach page")
                    enabled: sourceSelection.currentIndex >= 0 && pane.sourceTab < 0
                    onClicked: pane.attachPage(sourceSelection.currentValue)
                }
            }
            Button {
                text: qsTr("Attach selected text")
                enabled: sourceSelection.currentIndex >= 0 && pane.sourceTab < 0
                onClicked: pane.attachSelection(sourceSelection.currentValue)
            }
            Button {
                objectName: "chooseDocuments"
                text: qsTr("Choose files…")
                enabled: !documentAttachments.busy
                onClicked: filePicker.openDocuments()
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 50
                radius: 5
                color: dropTarget.containsDrag ? Qt.alpha(pane.shell.edge, 0.3) : pane.shell.surface
                border.color: pane.shell.edge
                Label {
                    anchors.centerIn: parent
                    text: qsTr("Drop text documents or PDFs here")
                }
                DropArea {
                    id: dropTarget
                    objectName: "dropDocuments"
                    anchors.fill: parent
                    onEntered: function(drag) {
                        drag.accepted = !documentAttachments.busy && drag.hasUrls && Boolean(drag.supportedActions & Qt.CopyAction)
                    }
                    onDropped: function(drop) {
                        if (!documentAttachments.busy && drop.hasUrls && (drop.supportedActions & Qt.CopyAction)) {
                            pane.attachDocuments(drop.urls)
                            drop.accept(Qt.CopyAction)
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: Boolean(pane.sourceMessage)
                text: pane.sourceMessage
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
            Repeater {
                model: pane.attachedPages
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: modelData.title
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }
                    ToolButton {
                        text: "×"
                        Accessible.name: qsTr("Remove attached source")
                        onClicked: pane.attachedPages = pane.attachedPages.filter(entry => entry.tabId !== modelData.tabId)
                    }
                }
            }
        }
    }

    Dialog {
        id: companionDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, shell.width - 30)
        modal: true
        title: qsTr("Switch companion")
        standardButtons: Dialog.Close
        ColumnLayout {
            width: parent.width
            Label { text: qsTr("Choose an existing companion") }
            ComboBox {
                id: companionChoices
                Layout.fillWidth: true
                model: [{ name: "", label: qsTr("Default companion") }].concat(workspace.companions.map(
                    entry => ({ name: entry.name, label: entry.name })))
                textRole: "label"
                valueRole: "name"
                onActivated: {
                    workspace.selectCompanion(currentValue)
                    companionDialog.close()
                }
            }
            Label { text: qsTr("Create a companion") }
            TextField {
                id: companionName
                Layout.fillWidth: true
                maximumLength: 60
                placeholderText: qsTr("Companion name")
            }
            TextArea {
                id: companionInstructions
                Layout.fillWidth: true
                Layout.preferredHeight: 85
                placeholderText: qsTr("What should this companion specialise in?")
                wrapMode: TextEdit.Wrap
                onTextChanged: if (length > 4000) remove(4000, length)
            }
            Button {
                text: qsTr("Save and use companion")
                enabled: Boolean(companionName.text.trim())
                onClicked: {
                    workspace.saveCompanion(companionName.text, companionInstructions.text)
                    companionName.clear()
                    companionInstructions.clear()
                    companionDialog.close()
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                visible: Boolean(workspace.selectedCompanion) && typeof companionExtras !== "undefined" && Boolean(companionExtras)
                spacing: 6
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Avatar and reference files")
                    font.weight: Font.DemiBold
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: companionBadgeField
                        objectName: "companionBadgeField"
                        Layout.preferredWidth: 80
                        maximumLength: 8
                        placeholderText: qsTr("Badge")
                        text: pane.companionProfile.badge || ""
                    }
                    TextField {
                        id: companionColorField
                        objectName: "companionColorField"
                        Layout.fillWidth: true
                        maximumLength: 7
                        placeholderText: "#638fdb"
                        text: pane.companionProfile.color || ""
                    }
                    Button {
                        objectName: "saveCompanionAvatar"
                        text: qsTr("Save avatar")
                        onClicked: {
                            if (companionExtras.setAvatar(workspace.selectedCompanion,
                                    companionBadgeField.text, companionColorField.text || "#638fdb")) {
                                pane.companionExtrasNotice = qsTr("Companion avatar saved.")
                            } else {
                                pane.companionExtrasNotice = qsTr("Use up to 4 characters and a #RRGGBB color.")
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: companionFilePathField
                        objectName: "companionFilePathField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Local file or folder path")
                    }
                    Button {
                        objectName: "addCompanionFile"
                        text: qsTr("Add file")
                        enabled: Boolean(companionFilePathField.text.trim())
                        onClicked: {
                            const raw = companionFilePathField.text.trim()
                            const url = raw.startsWith("file://") ? raw : "file://" + raw
                            const res = companionExtras.addFile(workspace.selectedCompanion, url)
                            if (res.ok) {
                                companionFilePathField.clear()
                                pane.companionExtrasNotice = ""
                            } else {
                                pane.companionExtrasNotice = res.error || qsTr("Could not attach reference file.")
                            }
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: Boolean(pane.companionExtrasNotice)
                    text: pane.companionExtrasNotice
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: pane.companionProfile.files || []
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: modelData.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        ToolButton {
                            text: "×"
                            Accessible.name: qsTr("Remove reference file")
                            onClicked: companionExtras.removeFile(workspace.selectedCompanion, modelData.id)
                        }
                    }
                }
            }
        }
        onOpened: {
            companionChoices.currentIndex = Math.max(0, companionChoices.indexOfValue(workspace.selectedCompanion))
            pane.companionExtrasNotice = ""
        }
    }

    Dialog {
        id: instructionsDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, shell.width - 30)
        modal: true
        title: qsTr("Companion instructions")
        standardButtons: Dialog.Save | Dialog.Cancel
        onOpened: instructionsField.text = workspace.instructions
        onAccepted: workspace.instructions = instructionsField.text
        TextArea {
            id: instructionsField
            placeholderText: qsTr("How should the companion work with you?")
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
        }
    }
}
