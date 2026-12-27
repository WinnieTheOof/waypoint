import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: pane
    objectName: "extensionsPane"
    property var shell: null
    property bool privateWindow: false
    property string notice: ""
    readonly property color surfaceColor: shell?.surface ?? "#222222"
    readonly property color edgeColor: shell?.edge ?? "#444444"
    readonly property var extensionList: typeof extensionRegistry !== "undefined" && extensionRegistry
        ? extensionRegistry.extensions : []

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        width: pane.availableWidth
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("Extensions")
            font.pixelSize: 22
            font.weight: Font.DemiBold
        }

        Label {
            Layout.fillWidth: true
            text: pane.privateWindow
                ? qsTr("Extensions are disabled in private windows.")
                : qsTr("Load unpacked Chromium extensions (Manifest V2 or V3) from local folders and inspect their requested permissions.")
            wrapMode: Text.Wrap
            opacity: 0.85
        }

        Frame {
            Layout.fillWidth: true
            visible: !pane.privateWindow
            background: Rectangle {
                color: pane.surfaceColor
                border.color: pane.edgeColor
                border.width: 1
                radius: 8
            }
            ColumnLayout {
                width: parent.width
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Install unpacked extension")
                    font.weight: Font.DemiBold
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    TextField {
                        id: extPathField
                        objectName: "extensionPathField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Path to unpacked extension directory containing manifest.json")
                    }
                    Button {
                        objectName: "installExtensionButton"
                        text: qsTr("Load unpacked")
                        highlighted: true
                        onClicked: {
                            if (typeof extensionRegistry === "undefined" || !extensionRegistry)
                                return
                            const res = extensionRegistry.installUnpacked(extPathField.text)
                            if (res.ok) {
                                extPathField.clear()
                                pane.notice = qsTr("Installed extension “%1”.").arg(res.name)
                            } else {
                                pane.notice = res.error || qsTr("Could not load extension.")
                            }
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: Boolean(pane.notice)
            text: pane.notice
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        Label {
            Layout.fillWidth: true
            visible: !pane.privateWindow && pane.extensionList.length === 0
            text: qsTr("No unpacked extensions installed yet.")
            opacity: 0.75
        }

        Repeater {
            model: pane.privateWindow ? [] : pane.extensionList
            delegate: Frame {
                required property var modelData
                Layout.fillWidth: true
                background: Rectangle {
                    color: pane.surfaceColor
                    border.color: pane.edgeColor
                    border.width: 1
                    radius: 8
                }
                ColumnLayout {
                    width: parent.width
                    spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        CheckBox {
                            checked: Boolean(modelData.enabled)
                            text: (modelData.name || "") + (modelData.version ? " v" + modelData.version : "")
                            font.weight: Font.DemiBold
                            onToggled: if (typeof extensionRegistry !== "undefined" && extensionRegistry) extensionRegistry.setEnabled(modelData.id, checked)
                        }
                        Label {
                            text: qsTr("MV%1").arg(modelData.manifestVersion || 3)
                            font.pixelSize: 11
                            opacity: 0.72
                        }
                        Item { Layout.fillWidth: true }
                        ToolButton {
                            text: qsTr("Remove")
                            onClicked: if (typeof extensionRegistry !== "undefined" && extensionRegistry) extensionRegistry.removeExtension(modelData.id)
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: Boolean(modelData.description)
                        text: modelData.description || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        opacity: 0.85
                    }
                    Label {
                        Layout.fillWidth: true
                        text: (modelData.path || "") + (modelData.status ? " · " + modelData.status : "")
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        font.pixelSize: 12
                        opacity: 0.72
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: (modelData.permissions || []).length > 0 || (modelData.hostPermissions || []).length > 0
                        text: qsTr("Permissions: %1").arg([...(modelData.permissions || []), ...(modelData.hostPermissions || [])].join(", "))
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                        opacity: 0.8
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 6
                        visible: Boolean(modelData.popupPath) || Boolean(modelData.sidePanelPath)
                            || Boolean(modelData.optionsPath) || (modelData.commands || []).length > 0

                        Label {
                            text: qsTr("Surfaces:")
                            font.pixelSize: 12
                            opacity: 0.72
                            height: 28
                            verticalAlignment: Text.AlignVCenter
                        }
                        Button {
                            visible: Boolean(modelData.popupPath)
                            text: qsTr("Popup")
                            enabled: !pane.privateWindow && Boolean(modelData.enabled) && Boolean(modelData.loadedInEngine)
                                && typeof extensionRegistry !== "undefined" && extensionRegistry
                                && extensionRegistry.extensionPageUrl(modelData.id, "popup").length > 0
                            onClicked: {
                                const url = extensionRegistry.extensionPageUrl(modelData.id, "popup")
                                if (url && pane.shell && typeof pane.shell.openTab === "function")
                                    pane.shell.openTab(url, true)
                            }
                        }
                        Button {
                            visible: Boolean(modelData.sidePanelPath)
                            text: qsTr("Side panel")
                            enabled: !pane.privateWindow && Boolean(modelData.enabled) && Boolean(modelData.loadedInEngine)
                                && typeof extensionRegistry !== "undefined" && extensionRegistry
                                && extensionRegistry.extensionPageUrl(modelData.id, "sidePanel").length > 0
                            onClicked: {
                                const url = extensionRegistry.extensionPageUrl(modelData.id, "sidePanel")
                                if (url && pane.shell && typeof pane.shell.openTab === "function")
                                    pane.shell.openTab(url, true)
                            }
                        }
                        Button {
                            visible: Boolean(modelData.optionsPath)
                            text: qsTr("Options")
                            enabled: !pane.privateWindow && Boolean(modelData.enabled) && Boolean(modelData.loadedInEngine)
                                && typeof extensionRegistry !== "undefined" && extensionRegistry
                                && extensionRegistry.extensionPageUrl(modelData.id, "options").length > 0
                            onClicked: {
                                const url = extensionRegistry.extensionPageUrl(modelData.id, "options")
                                if (url && pane.shell && typeof pane.shell.openTab === "function")
                                    pane.shell.openTab(url, true)
                            }
                        }
                        Label {
                            visible: (modelData.commands || []).length > 0
                            text: (modelData.commands || []).length === 1
                                ? qsTr("1 shortcut")
                                : qsTr("%1 shortcuts").arg((modelData.commands || []).length)
                            font.pixelSize: 12
                            opacity: 0.8
                            height: 28
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }
    }
}
