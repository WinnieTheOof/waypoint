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

    signal providerSelected(string providerId)

    anchors.centerIn: parent
    width: Math.min(540, Math.max(320, (shell ? shell.width : (parent ? parent.width : 560)) - 30))
    title: qsTr("Choose your AI provider")
    modal: true

    onOpened: {
        if (registry) {
            registry.refreshAvailability()
            let initial = registry.activeProvider || "codex"
            const list = registry.providers || []
            const activeEntry = list.find(entry => entry.id === initial)
            if (!registry.configured && (!activeEntry || !activeEntry.installed)) {
                const firstInstalled = list.find(entry => entry.installed)
                if (firstInstalled)
                    initial = firstInstalled.id
            }
            selectedProvider = initial
        }
    }

    function capabilitySummary(entry) {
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
            text: qsTr("Waypoint runs browser actions locally and sends page context only to the CLI provider you choose. Pick the CLI you are signed into on this machine.")
            wrapMode: Text.Wrap
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(providerColumn.implicitHeight + 6,
                Math.max(240, (dialog.shell ? dialog.shell.height : (dialog.parent ? dialog.parent.height : 640)) - 210))
            contentWidth: availableWidth
            contentHeight: providerColumn.implicitHeight
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            clip: true

            ColumnLayout {
                id: providerColumn
                width: parent.width
                spacing: 6

                Repeater {
                    model: dialog.registry ? dialog.registry.providers : []
                    delegate: Frame {
                        required property var modelData
                        objectName: "providerCard-" + modelData.id
                        Layout.fillWidth: true
                        padding: 8
                        background: Rectangle {
                            radius: 6
                            color: dialog.selectedProvider === modelData.id
                                ? Qt.alpha(typeof theme !== "undefined" ? theme.accent : palette.highlight, 0.14)
                                : "transparent"
                            border.width: dialog.selectedProvider === modelData.id ? 2 : 1
                            border.color: dialog.selectedProvider === modelData.id
                                ? (typeof theme !== "undefined" ? theme.accent : palette.highlight)
                                : Qt.alpha(typeof theme !== "undefined" ? theme.foreground : palette.text, 0.2)
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: dialog.selectedProvider = modelData.id
                        }

                        ColumnLayout {
                            width: parent.width
                            spacing: 2

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                RadioButton {
                                    objectName: "selectProvider-" + modelData.id
                                    text: modelData.name
                                    checked: dialog.selectedProvider === modelData.id
                                    onClicked: dialog.selectedProvider = modelData.id
                                }
                                Item { Layout.fillWidth: true }
                                Label {
                                    text: modelData.installed ? qsTr("Installed") : qsTr("Not found on PATH")
                                    color: modelData.installed
                                        ? (typeof theme !== "undefined" ? theme.accent : palette.highlight)
                                        : Qt.alpha(typeof theme !== "undefined" ? theme.foreground : palette.text, 0.65)
                                    font.weight: modelData.installed ? Font.DemiBold : Font.Normal
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                text: modelData.loginHint || ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                opacity: 0.85
                            }

                            Label {
                                Layout.fillWidth: true
                                text: dialog.capabilitySummary(modelData)
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                opacity: 0.7
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Each provider keeps separate model defaults, token usage attribution, and chat tags. Switching providers never silently shares an earlier chat’s context.")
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
                onClicked: if (dialog.registry) dialog.registry.refreshAvailability()
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Cancel")
                onClicked: dialog.close()
            }
            Button {
                objectName: "confirmProviderOnboarding"
                text: qsTr("Use selected provider")
                highlighted: true
                enabled: Boolean(dialog.registry)
                onClicked: {
                    if (dialog.registry && dialog.registry.completeOnboarding(dialog.selectedProvider)) {
                        dialog.providerSelected(dialog.selectedProvider)
                        dialog.close()
                    }
                }
            }
        }
    }
}
