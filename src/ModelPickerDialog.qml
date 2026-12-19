import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "modelPickerDialog"
    required property var catalog
    required property var prefs
    property var providers: typeof agentProviders !== "undefined" ? agentProviders : null
    property var shell: null
    property string chatId: ""
    property bool privateWindow: false
    property string scope: "profile"
    property string selectedProvider: "codex"
    property string selectedModel: ""
    property string selectedEffort: ""
    property bool clearingChatOverride: false
    property string notice: ""
    readonly property bool chatScopeAvailable: Boolean(chatId)
    readonly property var activeProviderDetails: {
        const list = dialog.providers ? (dialog.providers.providers || []) : []
        const found = list.find(entry => entry.id === dialog.selectedProvider)
        if (found)
            return found
        return {
            id: dialog.selectedProvider || "codex",
            name: dialog.selectedProvider === "claude" ? qsTr("Claude Code")
                : dialog.selectedProvider === "gemini" ? qsTr("Gemini CLI")
                : dialog.selectedProvider === "antigravity" ? qsTr("Antigravity CLI")
                : qsTr("OpenAI Codex"),
            installed: true,
            supportsModelDiscovery: dialog.selectedProvider === "codex",
            supportsEffort: dialog.selectedProvider !== "gemini",
            supportsLiveWebSearch: true,
            loginHint: ""
        }
    }
    readonly property bool effortSupported: Boolean(activeProviderDetails.supportsEffort)
    readonly property bool discoverySupported: Boolean(activeProviderDetails.supportsModelDiscovery)

    signal selectionChanged(var options)

    anchors.centerIn: parent
    width: Math.min(500, Math.max(320, (shell ? shell.width : (parent ? parent.width : 540)) - 30))
    title: qsTr("Provider, model and reasoning")
    modal: true

    readonly property var providerChoices: {
        const list = dialog.providers ? (dialog.providers.providers || []) : []
        if (list.length === 0)
            return [{ id: "codex", label: qsTr("OpenAI Codex") }]
        return list.map(entry => ({
            id: entry.id,
            label: entry.installed ? entry.name : qsTr("%1 (not found on PATH)").arg(entry.name)
        }))
    }

    readonly property var modelChoices: {
        const defaultLabel = dialog.selectedProvider === "codex"
            ? qsTr("Codex default")
            : qsTr("Provider default")
        const items = [{ id: "", label: defaultLabel }]
        const list = dialog.selectedProvider === "codex"
            ? (dialog.catalog ? (dialog.catalog.models || []) : [])
            : (dialog.providers ? (dialog.providers.modelsForProvider(dialog.selectedProvider) || []) : [])
        for (const entry of list) {
            const label = entry.default
                ? qsTr("%1 (default)").arg(entry.label || entry.id)
                : (entry.label || entry.id)
            items.push({ id: entry.id, label: label })
        }
        if (dialog.selectedModel && !items.some(entry => entry.id === dialog.selectedModel))
            items.push({ id: dialog.selectedModel, label: qsTr("%1 (unavailable)").arg(dialog.selectedModel) })
        return items
    }

    readonly property var effortChoices: {
        if (!dialog.effortSupported)
            return []
        const items = [{ id: "", label: qsTr("Default"), description: "" }]
        let supported = []
        if (dialog.selectedProvider === "codex") {
            const catalogModels = dialog.catalog ? (dialog.catalog.models || []) : []
            supported = dialog.catalog && catalogModels.length >= 0
                ? dialog.catalog.effortsForModel(dialog.selectedModel) : []
        } else if (dialog.providers) {
            supported = dialog.providers.effortsForProvider(dialog.selectedProvider) || []
        }
        for (const entry of supported) {
            items.push({
                id: entry.id,
                label: dialog.effortLabel(entry.id),
                description: entry.description || ""
            })
        }
        if (dialog.selectedEffort && !items.some(entry => entry.id === dialog.selectedEffort))
            items.push({ id: dialog.selectedEffort, label: dialog.effortLabel(dialog.selectedEffort), description: "" })
        return items
    }

    readonly property string selectedEffortDescription: {
        const match = dialog.effortChoices.find(entry => entry.id === dialog.selectedEffort)
        return match ? (match.description || "") : ""
    }

    function effortLabel(id) {
        if (id === "minimal")
            return qsTr("Minimal")
        if (id === "low")
            return qsTr("Low")
        if (id === "medium")
            return qsTr("Medium")
        if (id === "high")
            return qsTr("High")
        if (id === "xhigh")
            return qsTr("Extra high")
        return id || qsTr("Default")
    }

    function showFor(targetChatId = "", preferChatScope = true) {
        chatId = targetChatId || ""
        scope = (preferChatScope && Boolean(chatId)) ? "chat" : "profile"
        open()
    }

    function loadOptionsForProvider(providerId) {
        notice = ""
        clearingChatOverride = false
        if (!prefs) {
            selectedModel = ""
            selectedEffort = ""
            return
        }
        const current = (scope === "chat" && chatScopeAvailable)
            ? prefs.effectiveOptionsForProvider(chatId, providerId)
            : prefs.defaultsForProvider(providerId)
        selectedModel = current?.model || ""
        selectedEffort = current?.effort || ""
    }

    function reload() {
        selectedProvider = providers ? (providers.activeProvider || "codex") : "codex"
        loadOptionsForProvider(selectedProvider)
    }

    function resetSelection() {
        notice = ""
        if (scope === "chat" && chatScopeAvailable) {
            const profileDefaults = prefs ? prefs.defaultsForProvider(selectedProvider) : ({})
            selectedModel = profileDefaults?.model || ""
            selectedEffort = profileDefaults?.effort || ""
            clearingChatOverride = true
        } else {
            selectedModel = ""
            selectedEffort = ""
            clearingChatOverride = false
        }
    }

    function apply() {
        if (providers && !providers.completeOnboarding(selectedProvider)) {
            notice = qsTr("This tool is unavailable. Reopen the picker after installing it.")
            return
        }
        if (!prefs) {
            close()
            return
        }
        const payload = {
            model: selectedModel,
            effort: effortSupported ? selectedEffort : ""
        }
        let ok = false
        if (scope === "chat" && chatScopeAvailable) {
            if (clearingChatOverride)
                ok = prefs.clearChatOptionsForProvider(chatId, selectedProvider)
            else
                ok = prefs.saveChatOptionsForProvider(chatId, selectedProvider, payload)
        } else {
            ok = prefs.saveDefaultsForProvider(selectedProvider, payload)
        }
        if (!ok) {
            notice = qsTr("Could not save model preferences.")
            return
        }
        clearingChatOverride = false
        const resolved = scope === "chat" && chatScopeAvailable
            ? prefs.effectiveOptionsForProvider(chatId, selectedProvider)
            : prefs.defaultsForProvider(selectedProvider)
        selectionChanged(Object.assign({ provider: selectedProvider }, resolved))
        close()
    }

    onOpened: {
        if (!chatScopeAvailable)
            scope = "profile"
        if (providers)
            providers.refreshAvailability()
        reload()
        if (selectedProvider === "codex" && activeProviderDetails.installed && catalog && !catalog.busy && (!catalog.models || catalog.models.length === 0))
            catalog.refresh()
    }

    contentItem: ColumnLayout {
        spacing: 10

        ScrollView {
            id: bodyScroll
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(body.implicitHeight + 6,
                Math.max(200, (dialog.shell ? dialog.shell.height : (dialog.parent ? dialog.parent.height : 600)) - 185))
            contentWidth: availableWidth
            contentHeight: body.implicitHeight
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            clip: true

            ColumnLayout {
                id: body
                width: bodyScroll.availableWidth
                spacing: 10

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: Boolean(dialog.providers)
                    spacing: 4
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("AI CLI provider")
                    }
                    ComboBox {
                        id: providerCombo
                        objectName: "providerChoice"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "id"
                        Accessible.name: qsTr("AI CLI provider")
                        model: dialog.providerChoices
                        currentIndex: Math.max(0, dialog.providerChoices.findIndex(entry => entry.id === dialog.selectedProvider))
                        onActivated: {
                            const nextProvider = dialog.providerChoices[currentIndex]?.id || "codex"
                            dialog.selectedProvider = nextProvider
                            dialog.loadOptionsForProvider(nextProvider)
                            if (nextProvider === "codex" && dialog.activeProviderDetails.installed
                                    && dialog.catalog && !dialog.catalog.busy
                                    && (!dialog.catalog.models || dialog.catalog.models.length === 0)) {
                                dialog.catalog.refresh()
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: Boolean(dialog.activeProviderDetails.loginHint)
                        text: dialog.activeProviderDetails.loginHint || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        opacity: 0.78
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: dialog.chatScopeAvailable
                    spacing: 4
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Apply model choice to")
                    }
                    ComboBox {
                        id: scopeCombo
                        objectName: "modelScope"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "value"
                        Accessible.name: qsTr("Apply model choice to")
                        model: [
                            { value: "profile", label: qsTr("This profile") },
                            { value: "chat", label: qsTr("This chat") }
                        ]
                        currentIndex: dialog.scope === "chat" && dialog.chatScopeAvailable ? 1 : 0
                        onActivated: {
                            dialog.scope = currentValue
                            dialog.loadOptionsForProvider(dialog.selectedProvider)
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Model")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ComboBox {
                            id: modelCombo
                            objectName: "modelChoice"
                            Layout.fillWidth: true
                            textRole: "label"
                            valueRole: "id"
                            Accessible.name: qsTr("Model")
                            model: dialog.modelChoices
                            currentIndex: Math.max(0, dialog.modelChoices.findIndex(entry => entry.id === dialog.selectedModel))
                            onActivated: {
                                const nextModel = dialog.modelChoices[currentIndex]?.id ?? ""
                                dialog.selectedModel = nextModel
                                dialog.clearingChatOverride = false
                                if (dialog.selectedEffort && dialog.selectedProvider === "codex" && dialog.catalog) {
                                    const supported = dialog.catalog.effortsForModel(nextModel)
                                    if (supported.length > 0 && !supported.some(entry => entry.id === dialog.selectedEffort))
                                        dialog.selectedEffort = ""
                                }
                            }
                        }
                        Button {
                            objectName: "refreshModels"
                            visible: dialog.discoverySupported
                            text: dialog.catalog && dialog.catalog.busy ? qsTr("Refreshing…") : qsTr("Refresh")
                            enabled: dialog.activeProviderDetails.installed && Boolean(dialog.catalog) && !dialog.catalog.busy
                            onClicked: dialog.catalog.refresh()
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: dialog.discoverySupported && Boolean(dialog.catalog) && dialog.catalog.busy
                    spacing: 8
                    BusyIndicator {
                        running: dialog.discoverySupported && Boolean(dialog.catalog) && dialog.catalog.busy
                        implicitWidth: 20
                        implicitHeight: 20
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Loading available Codex models…")
                        wrapMode: Text.Wrap
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: dialog.effortSupported
                    spacing: 4
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Reasoning effort")
                    }
                    ComboBox {
                        id: effortCombo
                        objectName: "effortChoice"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "id"
                        Accessible.name: qsTr("Reasoning effort")
                        model: dialog.effortChoices
                        currentIndex: Math.max(0, dialog.effortChoices.findIndex(entry => entry.id === dialog.selectedEffort))
                        onActivated: {
                            dialog.selectedEffort = dialog.effortChoices[currentIndex]?.id ?? ""
                            dialog.clearingChatOverride = false
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: Boolean(dialog.selectedEffortDescription)
                        text: dialog.selectedEffortDescription
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        opacity: 0.78
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: !dialog.effortSupported
                    text: qsTr("Reasoning effort is not supported by this CLI provider.")
                    wrapMode: Text.Wrap
                    opacity: 0.78
                }

                Label {
                    Layout.fillWidth: true
                    visible: dialog.scope === "chat" && dialog.chatScopeAvailable
                        && (dialog.clearingChatOverride
                            || (Boolean(dialog.prefs) && !dialog.prefs.hasChatOptionsForProvider(dialog.chatId, dialog.selectedProvider)))
                    text: qsTr("Using profile default for this chat.")
                    wrapMode: Text.Wrap
                    opacity: 0.78
                }

                Label {
                    Layout.fillWidth: true
                    visible: dialog.privateWindow
                    text: qsTr("Private windows keep model choices only for this session.")
                    wrapMode: Text.Wrap
                    opacity: 0.78
                }

                Label {
                    objectName: "modelCatalogNotice"
                    Layout.fillWidth: true
                    visible: dialog.discoverySupported && Boolean(dialog.catalog && dialog.catalog.notice)
                    text: dialog.catalog ? dialog.catalog.notice : ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: Boolean(dialog.notice)
            text: dialog.notice
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "resetModelSelection"
                text: qsTr("Reset to default")
                onClicked: dialog.resetSelection()
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Cancel")
                onClicked: dialog.close()
            }
            Button {
                objectName: "applyModelSelection"
                enabled: dialog.activeProviderDetails.installed
                text: qsTr("Apply")
                onClicked: dialog.apply()
            }
        }
    }
}
