import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: pane
    required property var shell
    property string chatId: ""
    property var usage: ({})
    readonly property var totals: usage.totals || {}
    readonly property bool hasCalls: Boolean(totals.calls)
    readonly property real maximum: Math.max(1, ...(usage.days || []).map(day => (day.input || 0) + (day.output || 0)))
    contentWidth: availableWidth
    clip: true
    onVisibleChanged: reload()
    onChatIdChanged: reload()

    function reload() {
        usage = visible ? workspace.tokenUsage(range?.currentValue || 7, chatId) : {}
    }

    function showFor(owner) {
        chatId = owner || ""
    }

    function count(value) {
        return Number(value || 0).toLocaleString(Qt.locale(), "f", 0)
    }

    function categoryName(category) {
        switch (category) {
        case "chat": return qsTr("Chat")
        case "browser": return qsTr("Page actions")
        case "delegated": return qsTr("Delegated browsing")
        case "research": return qsTr("Public research")
        case "routine": return qsTr("Routines")
        case "meeting": return qsTr("Meeting notes")
        default: return category
        }
    }

    function dateLabel(date) {
        return Qt.formatDate(new Date(date + "T12:00:00"), "MMM d")
    }

    Connections {
        target: workspace
        function onTokenUsageChanged() { pane.reload() }
    }

    ColumnLayout {
        width: pane.availableWidth
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: pane.chatId ? chatHistory.chat(pane.chatId).title || qsTr("This chat") : qsTr("This profile")
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.weight: Font.DemiBold
            }
            Button {
                objectName: "showProfileTokenUsage"
                visible: Boolean(pane.chatId)
                text: qsTr("Profile usage")
                onClicked: pane.showFor("")
            }
            ComboBox {
                id: range
                objectName: "tokenUsageRange"
                Accessible.name: qsTr("Usage period")
                textRole: "label"
                valueRole: "days"
                model: [{ label: qsTr("Last 7 days"), days: 7 }, { label: qsTr("Last 30 days"), days: 30 }]
                onCurrentValueChanged: pane.reload()
            }
        }

        Label {
            Layout.fillWidth: true
            visible: !pane.hasCalls
            wrapMode: Text.Wrap
            text: qsTr("No Codex token usage recorded for this period.")
        }

        GridLayout {
            Layout.fillWidth: true
            visible: pane.hasCalls
            columns: width >= 480 ? 4 : 2
            rowSpacing: 10
            columnSpacing: 12
            Repeater {
                model: [
                    { label: qsTr("Input tokens"), value: pane.totals.input, key: "input" },
                    { label: qsTr("Output tokens"), value: pane.totals.output, key: "output" },
                    { label: qsTr("Cached input"), value: pane.totals.cached, key: "cached" },
                    { label: qsTr("Model calls"), value: pane.totals.calls, key: "calls" }
                ]
                delegate: ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 2
                    Label { text: modelData.label }
                    Label {
                        objectName: "tokenUsage-" + modelData.key
                        text: pane.count(modelData.value)
                        font.pixelSize: 22
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: pane.hasCalls
            text: qsTr("Cached tokens are included in input tokens.")
            wrapMode: Text.Wrap
        }

        Label { visible: pane.hasCalls; text: qsTr("Daily tokens"); font.weight: Font.DemiBold }
        RowLayout {
            Layout.fillWidth: true
            visible: pane.hasCalls
            spacing: 3
            Repeater {
                model: pane.usage.days || []
                delegate: Item {
                    required property var modelData
                    readonly property real tokens: (modelData.input || 0) + (modelData.output || 0)
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 76
                    Accessible.name: qsTr("%1 · %2 tokens").arg(pane.dateLabel(modelData.date)).arg(pane.count(tokens))
                    HoverHandler { id: hover }
                    ToolTip.visible: hover.hovered
                    ToolTip.text: Accessible.name
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(34, parent.width)
                        height: Math.max(2, parent.height * parent.tokens / pane.maximum)
                        radius: 2
                        color: parent.tokens ? theme.accent : pane.shell.edge
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: pane.hasCalls
            Label { text: pane.usage.days?.length ? pane.dateLabel(pane.usage.days[0].date) : "" }
            Item { Layout.fillWidth: true }
            Label { text: qsTr("Today") }
        }

        Repeater {
            model: pane.usage.categories || []
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: pane.categoryName(modelData.category)
                    elide: Text.ElideRight
                }
                Label {
                    text: qsTr("%1 tokens · %2 calls").arg(pane.count(modelData.input + modelData.output))
                        .arg(pane.count(modelData.calls))
                }
            }
        }

        Label {
            visible: pane.hasCalls && (pane.usage.providers || []).length > 0
            text: qsTr("By provider")
            font.weight: Font.DemiBold
        }

        Repeater {
            model: pane.usage.providers || []
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: modelData.label || modelData.provider
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }
                Label {
                    text: qsTr("%1 tokens · %2 calls").arg(pane.count(modelData.input + modelData.output))
                        .arg(pane.count(modelData.calls))
                }
            }
        }
    }
}
