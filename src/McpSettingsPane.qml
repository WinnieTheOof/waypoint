import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: pane
    objectName: "mcpPane"
    property var shell: null
    property bool privateWindow: false
    property string notice: ""
    property string lastToolResult: ""
    readonly property color surfaceColor: shell?.surface ?? "#222222"
    readonly property color edgeColor: shell?.edge ?? "#444444"
    readonly property var serverList: typeof mcpClient !== "undefined" && mcpClient ? mcpClient.servers : []

    contentWidth: availableWidth
    clip: true

    Connections {
        target: typeof mcpClient !== "undefined" ? mcpClient : null
        function onDiscoveryFinished(serverId, ok, message) {
            pane.notice = message
        }
        function onToolCallFinished(serverId, toolName, ok, output) {
            pane.notice = ok ? qsTr("Ran MCP tool “%1”.").arg(toolName) : output
            pane.lastToolResult = output
        }
    }

    ColumnLayout {
        width: pane.availableWidth
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("MCP integrations")
            font.pixelSize: 22
            font.weight: Font.DemiBold
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Connect opt-in remote HTTP MCP servers (https:// or localhost). Every tool defaults to Ask before running.")
            wrapMode: Text.Wrap
            opacity: 0.85
        }

        Frame {
            Layout.fillWidth: true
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
                    text: qsTr("Add remote MCP server")
                    font.weight: Font.DemiBold
                }
                TextField {
                    id: serverNameField
                    objectName: "mcpServerNameField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Server name (for example, Docs MCP)")
                }
                TextField {
                    id: serverUrlField
                    objectName: "mcpServerUrlField"
                    Layout.fillWidth: true
                    placeholderText: "https://mcp.example.com/rpc"
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: authHeaderField
                        Layout.preferredWidth: 160
                        text: "Authorization"
                        placeholderText: qsTr("Auth header")
                    }
                    TextField {
                        id: authTokenField
                        objectName: "mcpAuthTokenField"
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        placeholderText: qsTr("Optional API key or Bearer token")
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Button {
                        objectName: "addMcpServerButton"
                        text: qsTr("Add server")
                        highlighted: true
                        onClicked: {
                            if (typeof mcpClient === "undefined" || !mcpClient)
                                return
                            const res = mcpClient.addServer(serverNameField.text, serverUrlField.text,
                                authHeaderField.text, authTokenField.text)
                            if (res.ok) {
                                serverNameField.clear()
                                serverUrlField.clear()
                                authTokenField.clear()
                                pane.notice = qsTr("Added MCP server. Choose Discover tools to test the connection.")
                            } else {
                                pane.notice = res.error || qsTr("Could not add MCP server.")
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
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

        Frame {
            Layout.fillWidth: true
            visible: Boolean(pane.lastToolResult)
            background: Rectangle {
                color: pane.surfaceColor
                border.color: pane.edgeColor
                border.width: 1
                radius: 8
            }
            ColumnLayout {
                width: parent.width
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Latest MCP tool output")
                        font.weight: Font.DemiBold
                    }
                    ToolButton {
                        text: qsTr("Clear")
                        onClicked: pane.lastToolResult = ""
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: pane.lastToolResult
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: pane.serverList.length === 0
            text: qsTr("No MCP servers configured yet.")
            opacity: 0.75
        }

        Repeater {
            model: pane.serverList
            delegate: Frame {
                id: serverCard
                required property var modelData
                readonly property string serverId: modelData.id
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
                            text: modelData.name || ""
                            font.weight: Font.DemiBold
                            onToggled: if (typeof mcpClient !== "undefined" && mcpClient) mcpClient.setServerEnabled(modelData.id, checked)
                        }
                        Label {
                            visible: Boolean(modelData.hasAuth)
                            text: qsTr("Auth configured")
                            font.pixelSize: 11
                            opacity: 0.72
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            text: qsTr("Discover tools")
                            enabled: typeof mcpClient !== "undefined" && mcpClient && !mcpClient.busy
                            onClicked: mcpClient.discoverTools(modelData.id)
                        }
                        ToolButton {
                            text: qsTr("Remove")
                            onClicked: if (typeof mcpClient !== "undefined" && mcpClient) mcpClient.removeServer(modelData.id)
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: (modelData.endpoint || "") + (modelData.status ? " · " + modelData.status : "")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        opacity: 0.75
                        font.pixelSize: 12
                    }
                    Repeater {
                        model: modelData.tools || []
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 6
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.name || ""
                                    textFormat: Text.PlainText
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: Boolean(modelData.description)
                                    text: modelData.description || ""
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    opacity: 0.75
                                    font.pixelSize: 12
                                }
                            }
                            ComboBox {
                                model: [
                                    { value: "ask", label: qsTr("Ask") },
                                    { value: "allow", label: qsTr("Allow") },
                                    { value: "block", label: qsTr("Block") }
                                ]
                                textRole: "label"
                                valueRole: "value"
                                currentIndex: Math.max(0, indexOfValue(modelData.permission || "ask"))
                                onActivated: {
                                    if (typeof mcpClient !== "undefined" && mcpClient && currentValue)
                                        mcpClient.setToolPermission(serverCard.serverId, modelData.name, currentValue)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
