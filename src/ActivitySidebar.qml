import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

Rectangle {
    id: rail
    required property var shell
    required property var tabs
    required property var agent
    signal picked()
    color: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.035))
    property var chats: []
    function refresh() {
        chats = visible && !shell.privateWindow ? chatHistory.search("", false).slice(0, 5) : []
    }
    function isItemHidden(itemId) {
        if (typeof browserSettings === "undefined" || !browserSettings)
            return false
        return browserSettings.hiddenSidebarItems.indexOf(itemId) >= 0
    }
    onVisibleChanged: refresh()
    Component.onCompleted: refresh()
    Connections {
        target: chatHistory
        enabled: rail.visible
        function onChanged() { rail.refresh() }
    }

    component Entry: ItemDelegate {
        id: entry
        property string outline: ""
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: 37
        leftPadding: 11
        rightPadding: 10
        background: Rectangle {
            radius: 8
            color: entry.highlighted ? Qt.alpha(theme.accent, 0.14)
                : entry.hovered || entry.visualFocus ? Qt.alpha(theme.foreground, 0.09) : "transparent"
            border.width: entry.visualFocus ? 1 : 0
            border.color: theme.accent
        }
        contentItem: RowLayout {
            spacing: 11
            Shape {
                implicitWidth: 20
                implicitHeight: 20
                ShapePath {
                    fillColor: "transparent"
                    strokeColor: entry.highlighted ? theme.accent : Qt.alpha(theme.foreground, 0.74)
                    strokeWidth: 1.5
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: entry.outline }
                }
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                textFormat: Text.PlainText
                text: entry.text
                font.pixelSize: 14
                font.weight: entry.highlighted ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
                color: theme.foreground
                ToolTip.visible: entry.hovered && truncated
                ToolTip.text: text.replace(/&/g, "&amp;").replace(/</g, "&lt;")
            }
        }
        onClicked: rail.picked()
    }
    component Caption: Label {
        Layout.fillWidth: true
        Layout.topMargin: 13
        Layout.leftMargin: 10
        font.pixelSize: 12
        font.weight: Font.DemiBold
        color: Qt.alpha(theme.foreground, 0.62)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 2
        Entry {
            objectName: "sideSearch"
            text: qsTr("Search tabs and chats")
            outline: "M15 8.5 A6.5 6.5 0 1 1 2 8.5 A6.5 6.5 0 1 1 15 8.5 M13 13 L18 18"
            onClicked: rail.shell.openWorkspaceSearch()
        }
        Entry {
            objectName: "sideNewTab"
            text: qsTr("New tab")
            outline: "M3 10 H17 M10 3 V17"
            onClicked: rail.shell.openTab("", true, null)
        }
        Entry {
            objectName: "sideChats"
            visible: !rail.isItemHidden("chats")
            text: qsTr("Chat history")
            outline: "M6 3 H14 Q18 3 18 7 V11 Q18 15 14 15 H8 L3 18 V14 Q2 13 2 11 V7 Q2 3 6 3 Z"
            highlighted: rail.shell.libraryVisible && rail.shell.libraryMode === "chats"
            onClicked: rail.shell.openChats()
        }
        Entry {
            objectName: "sideRoutines"
            visible: !rail.isItemHidden("routines")
            text: !rail.shell.privateWindow && routineScheduler.pendingCount
                ? qsTr("Routines (%1)").arg(routineScheduler.pendingCount) : qsTr("Routines")
            outline: "M18 10 A8 8 0 1 1 2 10 A8 8 0 1 1 18 10 M10 5 V10 L14 12"
            highlighted: rail.shell.libraryVisible && rail.shell.libraryMode === "routines"
            onClicked: routineScheduler.pendingCount ? rail.shell.reviewAgentMatches() : rail.shell.openDashboardLibrary("routines")
        }
        Entry {
            objectName: "sideSkills"
            visible: !rail.isItemHidden("skills")
            text: qsTr("Skills")
            outline: "M9 2 Q10 9 17 10 Q10 11 9 18 Q8 11 1 10 Q8 9 9 2 Z M16 1 V6 M13.5 3.5 H18.5"
            highlighted: rail.shell.libraryVisible && rail.shell.libraryMode === "workflows"
            onClicked: rail.shell.openSkills()
        }
        Entry {
            objectName: "sideMeetings"
            visible: !rail.isItemHidden("meetings")
            text: qsTr("Meetings")
            outline: "M2 8 V12 M6 5 V15 M10 2 V18 M14 6 V14 M18 8 V12"
            highlighted: rail.shell.libraryVisible && rail.shell.libraryMode === "meetings"
            onClicked: rail.shell.openMeetings()
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                width: parent.width
                spacing: 2
                Caption { text: qsTr("Recent chats"); visible: rail.chats.length > 0 }
                Repeater {
                    model: rail.chats
                    delegate: Entry {
                        required property var modelData
                        text: modelData.title
                        outline: "M6 3 H14 Q18 3 18 7 V11 Q18 15 14 15 H8 L3 18 V14 Q2 13 2 11 V7 Q2 3 6 3 Z"
                        highlighted: modelData.id === rail.agent.chatId && rail.shell.companionVisible
                        enabled: rail.agent.canSwitchChat && rail.agent.sourcesReady
                        onClicked: rail.shell.resumeChat(modelData.id)
                    }
                }
                Caption { text: qsTr("Tabs") }
                Repeater {
                    model: rail.tabs
                    delegate: Entry {
                        required property string heading
                        required property int tabId
                        required property string ownerChat
                        visible: !ownerChat || ownerChat === rail.agent.chatId
                        text: heading || qsTr("New tab")
                        outline: "M5 2 H12 L16 6 V18 H5 Z M12 2 V6 H16"
                        highlighted: !rail.shell.libraryVisible && rail.shell.activeTabId === tabId
                        onClicked: rail.shell.chooseTab(tabId)
                    }
                }
            }
        }
        Entry {
            objectName: "sideHelp"
            text: qsTr("Help")
            outline: "M10 18 A8 8 0 1 1 10 2 A8 8 0 1 1 10 18 M7.8 7.5 A2.4 2.4 0 1 1 11.4 9.6 C10.4 10.2 10 10.8 10 12 M10 14.5 V14.7"
            highlighted: rail.shell.libraryVisible && rail.shell.libraryMode === "help"
            onClicked: rail.shell.openHelp()
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Entry {
                objectName: "sideSettings"
                text: qsTr("Settings")
                outline: "M2 6 H8 M12 6 H18 M2 14 H5 M9 14 H18 M12 6 A2 2 0 1 1 8 6 A2 2 0 1 1 12 6 M9 14 A2 2 0 1 1 5 14 A2 2 0 1 1 9 14"
                onClicked: rail.shell.openSettings()
            }
            ToolButton {
                id: customizeSidebarButton
                objectName: "customizeSidebarButton"
                implicitWidth: 34
                implicitHeight: 37
                text: "⋯"
                Accessible.name: qsTr("Customize sidebar")
                ToolTip.visible: hovered
                ToolTip.text: Accessible.name
                onClicked: sidebarCustomizeMenu.open()
                Menu {
                    id: sidebarCustomizeMenu
                    objectName: "sidebarCustomizeMenu"
                    MenuItem {
                        objectName: "toggleSidebarChats"
                        text: qsTr("Chat history")
                        checkable: true
                        checked: !rail.isItemHidden("chats")
                        onTriggered: if (typeof browserSettings !== "undefined" && browserSettings) browserSettings.setSidebarItemHidden("chats", !rail.isItemHidden("chats"))
                    }
                    MenuItem {
                        objectName: "toggleSidebarRoutines"
                        text: qsTr("Routines")
                        checkable: true
                        checked: !rail.isItemHidden("routines")
                        onTriggered: if (typeof browserSettings !== "undefined" && browserSettings) browserSettings.setSidebarItemHidden("routines", !rail.isItemHidden("routines"))
                    }
                    MenuItem {
                        objectName: "toggleSidebarSkills"
                        text: qsTr("Skills")
                        checkable: true
                        checked: !rail.isItemHidden("skills")
                        onTriggered: if (typeof browserSettings !== "undefined" && browserSettings) browserSettings.setSidebarItemHidden("skills", !rail.isItemHidden("skills"))
                    }
                    MenuItem {
                        objectName: "toggleSidebarMeetings"
                        text: qsTr("Meetings")
                        checkable: true
                        checked: !rail.isItemHidden("meetings")
                        onTriggered: if (typeof browserSettings !== "undefined" && browserSettings) browserSettings.setSidebarItemHidden("meetings", !rail.isItemHidden("meetings"))
                    }
                }
            }
        }
    }
}
