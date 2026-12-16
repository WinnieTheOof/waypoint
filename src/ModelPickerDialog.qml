import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "modelPickerDialog"
    required property var catalog
    required property var prefs
    property var shell: null
    property string chatId: ""
    property bool privateWindow: false
    property string scope: "profile"
    property string selectedModel: ""
    property string selectedEffort: ""
    property bool clearingChatOverride: false
    property string notice: ""
    readonly property bool chatScopeAvailable: Boolean(chatId)

    signal selectionChanged(var options)

    anchors.centerIn: parent
    width: Math.min(480, Math.max(300, (shell ? shell.width : (parent ? parent.width : 520)) - 30))
    title: qsTr("Model and reasoning")
    modal: true

    readonly property var modelChoices: {
        const items = [{ id: "", label: qsTr("Codex default") }]
        const list = dialog.catalog ? (dialog.catalog.models || []) : []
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
        const catalogModels = dialog.catalog ? (dialog.catalog.models || []) : []
        const items = [{ id: "", label: qsTr("Default"), description: "" }]
        const supported = dialog.catalog && catalogModels.length >= 0
            ? dialog.catalog.effortsForModel(dialog.selectedModel) : []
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

    function reload() {
        notice = ""
        clearingChatOverride = false
        if (!prefs) {
            selectedModel = ""
            selectedEffort = ""
            return
        }
        const current = (scope === "chat" && chatScopeAvailable)
            ? prefs.effectiveOptions(chatId) : prefs.defaults
        selectedModel = current?.model || ""
        selectedEffort = current?.effort || ""
    }

    function resetSelection() {
        notice = ""
        if (scope === "chat" && chatScopeAvailable) {
            const profileDefaults = prefs ? prefs.defaults : ({})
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
        if (!prefs) {
            close()
            return
        }
        let ok = false
        if (scope === "chat" && chatScopeAvailable) {
            if (clearingChatOverride)
                ok = prefs.clearChatOptions(chatId)
            else
                ok = prefs.saveChatOptions(chatId, { model: selectedModel, effort: selectedEffort })
        } else {
            ok = prefs.saveDefaults({ model: selectedModel, effort: selectedEffort })
        }
        if (!ok) {
            notice = qsTr("Could not save model preferences.")
            return
        }
        clearingChatOverride = false
        selectionChanged(scope === "chat" && chatScopeAvailable ? prefs.effectiveOptions(chatId) : prefs.defaults)
        close()
    }

    onOpened: {
        if (!chatScopeAvailable)
            scope = "profile"
        reload()
        if (catalog && !catalog.busy && (!catalog.models || catalog.models.length === 0))
            catalog.refresh()
    }

    contentItem: ColumnLayout {
        spacing: 10

        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(implicitHeight,
                Math.max(140, (dialog.shell ? dialog.shell.height : (dialog.parent ? dialog.parent.height : 600)) - 185))
            contentWidth: availableWidth
            implicitHeight: body.implicitHeight
            clip: true

            ColumnLayout {
                id: body
                width: parent.width
                spacing: 10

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
                            dialog.reload()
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
                                if (dialog.selectedEffort && dialog.catalog) {
                                    const supported = dialog.catalog.effortsForModel(nextModel)
                                    if (supported.length > 0 && !supported.some(entry => entry.id === dialog.selectedEffort))
                                        dialog.selectedEffort = ""
                                }
                            }
                        }
                        Button {
                            objectName: "refreshModels"
                            text: dialog.catalog && dialog.catalog.busy ? qsTr("Refreshing…") : qsTr("Refresh")
                            enabled: Boolean(dialog.catalog) && !dialog.catalog.busy
                            onClicked: dialog.catalog.refresh()
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: Boolean(dialog.catalog) && dialog.catalog.busy
                    spacing: 8
                    BusyIndicator {
                        running: Boolean(dialog.catalog) && dialog.catalog.busy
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
                    visible: dialog.scope === "chat" && dialog.chatScopeAvailable
                        && (dialog.clearingChatOverride
                            || (Boolean(dialog.prefs && dialog.prefs.defaults) && !dialog.prefs.hasChatOptions(dialog.chatId)))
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
                    visible: Boolean(dialog.catalog && dialog.catalog.notice)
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
                text: qsTr("Apply")
                onClicked: dialog.apply()
            }
        }
    }
}
