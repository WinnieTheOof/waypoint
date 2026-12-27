import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "providerOnboardingDialog"
    property var registry: typeof agentProviders !== "undefined" ? agentProviders : null
    property var shell: null
    property bool privateWindow: false
    property string selectedProvider: "codex"

    readonly property bool canDefer: Boolean(registry && registry.needsOnboarding && !privateWindow)
    readonly property var selectedEntry: registry
        ? (registry.providers.find(entry => entry.id === selectedProvider) || null) : null
    readonly property bool selectedInstalled: Boolean(selectedEntry && selectedEntry.installed)
    readonly property bool selectedIsHttp: Boolean(selectedEntry && selectedEntry.isHttp)
    signal providerSelected(string providerId, bool initialSetup)
    signal setupSkipped()

    anchors.centerIn: parent
    width: Math.min(560, Math.max(320, (shell ? shell.width : (parent ? parent.width : 580)) - 30))
    height: Math.min(720, (shell ? shell.height : (parent ? parent.height : 660)) - 30)
    title: canDefer ? qsTr("Welcome to Waypoint") : qsTr("Choose your AI provider")
    modal: true
    onRejected: {
        if (canDefer && registry.deferSetup())
            setupSkipped()
    }

    function refresh(preferred) {
        if (!registry)
            return
        registry.refreshAvailability()
        const list = registry.providers
        const current = list.find(entry => entry.id === preferred && (entry.installed || entry.isHttp))
        selectedProvider = current?.id || list.find(entry => entry.installed)?.id || ""
    }

    onOpened: {
        refresh(registry?.activeProvider || "")
        codexConfig.checked = Boolean(registry?.allowCodexSessionConfig)
    }

    function capabilitySummary(entry) {
        if (entry.isHttp) {
            const httpParts = [qsTr("Direct HTTP API"), qsTr("Custom endpoint & model")]
            if (entry.hasApiKey)
                httpParts.push(qsTr("API key saved"))
            return httpParts.join(" · ")
        }
        const parts = []
        if (entry.supportsLiveWebSearch)
            parts.push(qsTr("Live web search"))
        if (entry.supportsEffort)
            parts.push(qsTr("Reasoning effort"))
        else
            parts.push(qsTr("No effort control"))
        if (entry.supportsModelDiscovery)
            parts.push(qsTr("Dynamic model list"))
        else
            parts.push(qsTr("Curated models"))
        return parts.join(" · ")
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: dialog.canDefer
                ? qsTr("Start browsing now or choose an AI provider for the companion. You can set it up later from Companion.")
                : qsTr("Choose a command-line tool you’ve installed and signed into. Waypoint sends your request and selected context to that provider.")
            wrapMode: Text.Wrap
        }

        ScrollView {
            id: providerScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 60
            contentWidth: availableWidth
            contentHeight: providerColumn.implicitHeight
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            clip: true

            ColumnLayout {
                id: providerColumn
                width: providerScroll.availableWidth
                spacing: 8

                Repeater {
                    model: dialog.registry ? dialog.registry.providers : []
                    delegate: Frame {
                        id: card
                        required property var modelData
                        objectName: "providerCard-" + modelData.id
                        Layout.fillWidth: true
                        padding: 10
                        background: Rectangle {
                            radius: 8
                            color: dialog.selectedProvider === card.modelData.id
                                ? Qt.alpha(typeof theme !== "undefined" ? theme.accent : palette.highlight, 0.14)
                                : "transparent"
                            border.width: dialog.selectedProvider === card.modelData.id ? 2 : 1
                            border.color: dialog.selectedProvider === card.modelData.id
                                ? (typeof theme !== "undefined" ? theme.accent : palette.highlight)
                                : Qt.alpha(typeof theme !== "undefined" ? theme.foreground : palette.text, 0.2)
                        }

                        TapHandler {
                            enabled: card.modelData.installed || card.modelData.isHttp
                            onTapped: dialog.selectedProvider = card.modelData.id
                        }

                        contentItem: ColumnLayout {
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                RadioButton {
                                    objectName: "selectProvider-" + card.modelData.id
                                    text: card.modelData.name
                                    topPadding: 0
                                    bottomPadding: 0
                                    enabled: card.modelData.installed || card.modelData.isHttp
                                    checked: dialog.selectedProvider === card.modelData.id
                                    onClicked: dialog.selectedProvider = card.modelData.id
                                }
                                Item { Layout.fillWidth: true }
                                Label {
                                    text: card.modelData.isHttp
                                        ? (card.modelData.installed ? qsTr("Configured") : qsTr("API setup needed"))
                                        : (card.modelData.installed ? qsTr("Installed") : qsTr("Not found on PATH"))
                                    color: card.modelData.installed
                                        ? (typeof theme !== "undefined" ? theme.accent : palette.highlight)
                                        : Qt.alpha(typeof theme !== "undefined" ? theme.foreground : palette.text, 0.65)
                                    font.weight: card.modelData.installed ? Font.DemiBold : Font.Normal
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                Layout.leftMargin: 28
                                text: card.modelData.loginHint || ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                opacity: 0.85
                            }

                            Label {
                                Layout.fillWidth: true
                                Layout.leftMargin: 28
                                text: dialog.capabilitySummary(card.modelData)
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                opacity: 0.7
                                font.pixelSize: 12
                            }

                            ColumnLayout {
                                visible: Boolean(card.modelData.isHttp && dialog.selectedProvider === card.modelData.id)
                                Layout.fillWidth: true
                                Layout.leftMargin: 28
                                Layout.topMargin: 6
                                spacing: 6

                                Label {
                                    text: qsTr("Endpoint URL")
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                }
                                TextField {
                                    id: httpEndpointField
                                    objectName: "httpEndpointField-" + card.modelData.id
                                    Layout.fillWidth: true
                                    text: card.modelData.endpoint || card.modelData.defaultEndpoint || ""
                                    placeholderText: card.modelData.defaultEndpoint || ""
                                    selectByMouse: true
                                }

                                Label {
                                    text: qsTr("Model ID")
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                }
                                TextField {
                                    id: httpModelField
                                    objectName: "httpModelField-" + card.modelData.id
                                    Layout.fillWidth: true
                                    text: card.modelData.model || card.modelData.defaultModel || ""
                                    placeholderText: card.modelData.defaultModel || ""
                                    selectByMouse: true
                                }

                                Label {
                                    text: qsTr("API key")
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                }
                                TextField {
                                    id: httpApiKeyField
                                    objectName: "httpApiKeyField-" + card.modelData.id
                                    Layout.fillWidth: true
                                    echoMode: TextInput.Password
                                    placeholderText: card.modelData.hasApiKey
                                        ? qsTr("API key saved (enter a new key to replace)")
                                        : qsTr("Optional for localhost; required for HTTPS")
                                    selectByMouse: true
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Local loopback endpoints such as Ollama (http://127.0.0.1:11434/v1/chat/completions) and LM Studio do not require an API key. Remote endpoints must use HTTPS.")
                                    wrapMode: Text.Wrap
                                    opacity: 0.72
                                    font.pixelSize: 11
                                }

                                Label {
                                    Layout.fillWidth: true
                                    visible: Boolean(dialog.registry && dialog.registry.httpConfigError)
                                    text: dialog.registry ? dialog.registry.httpConfigError : ""
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    color: "#ef4444"
                                    font.pixelSize: 12
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Button {
                                        objectName: "saveHttpProviderButton-" + card.modelData.id
                                        text: qsTr("Save configuration")
                                        enabled: Boolean(dialog.registry)
                                        onClicked: {
                                            if (dialog.registry && dialog.registry.configureHttpProvider(
                                                    card.modelData.id, httpEndpointField.text,
                                                    httpModelField.text, httpApiKeyField.text, false)) {
                                                httpApiKeyField.text = ""
                                            }
                                        }
                                    }
                                    Button {
                                        objectName: "clearHttpKeyButton-" + card.modelData.id
                                        text: qsTr("Clear key")
                                        visible: Boolean(card.modelData.hasApiKey)
                                        enabled: Boolean(dialog.registry && card.modelData.hasApiKey)
                                        onClicked: {
                                            if (dialog.registry)
                                                dialog.registry.clearHttpApiKey(card.modelData.id)
                                        }
                                    }
                                    Item { Layout.fillWidth: true }
                                }
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            visible: !dialog.privateWindow && dialog.selectedProvider === "codex" && dialog.selectedInstalled
                && Boolean(dialog.registry?.codexConfigPresent || dialog.registry?.allowCodexSessionConfig)
            Layout.fillWidth: true
            spacing: 0
            CheckBox {
                id: codexConfig
                objectName: "allowCodexSessionConfig"
                text: qsTr("Reuse Codex with my local configuration")
            }
            Label {
                Layout.fillWidth: true
                font.pixelSize: 12
                wrapMode: Text.Wrap
                text: qsTr("Faster browser steps can use your Codex settings, including custom instructions and integrations. Enable only if you trust this configuration.")
            }
        }

        Label {
            Layout.fillWidth: true
            text: dialog.selectedInstalled
                ? qsTr("Installed means Waypoint found the tool. Sign in separately before sending a request.")
                : qsTr("No supported tools found. Install one and re-check, or keep browsing without AI.")
            wrapMode: Text.Wrap
            opacity: 0.78
            font.pixelSize: 12
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "refreshProvidersButton"
                text: qsTr("Re-check CLIs")
                enabled: Boolean(dialog.registry)
                onClicked: dialog.refresh(dialog.selectedProvider)
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "browseWithoutAI"
                text: dialog.canDefer ? qsTr("Browse without AI") : qsTr("Cancel")
                highlighted: dialog.canDefer && !dialog.selectedInstalled
                onClicked: dialog.reject()
            }
            Button {
                objectName: "confirmProviderOnboarding"
                text: qsTr("Use provider")
                visible: dialog.selectedInstalled
                highlighted: true
                enabled: dialog.selectedInstalled
                onClicked: {
                    const wasConfigured = Boolean(dialog.registry && dialog.registry.configured)
                    if (dialog.registry && dialog.registry.completeOnboarding(dialog.selectedProvider)) {
                        if (dialog.selectedProvider === "codex" && !dialog.privateWindow)
                            dialog.registry.allowCodexSessionConfig = codexConfig.checked
                        dialog.providerSelected(dialog.selectedProvider, !wasConfigured)
                        dialog.close()
                    } else {
                        dialog.refresh(dialog.selectedProvider)
                    }
                }
            }
        }
    }
}
