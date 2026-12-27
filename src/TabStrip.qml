import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ListView {
    id: strip
    required property var shell
    property bool chatRow: false
    property string ownerChat: ""
    property Item transferTarget: null
    property Item splitTarget: null
    orientation: ListView.Horizontal
    clip: true
    currentIndex: shell.activeOwner === ownerChat && (!chatRow || ownerChat) ? shell.activeIndex : -1
    property int draggingTab: -1
    property var dropTarget: null

    onCurrentIndexChanged: Qt.callLater(() => {
        if (currentIndex >= 0)
            positionViewAtIndex(currentIndex, ListView.Contain)
    })

    function updateDrag(point) {
        const hit = mapFromItem(null, point.x, point.y)
        if (!contains(hit)) {
            const splitHit = splitTarget?.visible
                && splitTarget.contains(splitTarget.mapFromItem(null, point.x, point.y))
            if (splitHit && !chatRow && shell.canSplitTab(draggingTab)) {
                dropTarget = { split: true }
                return
            }
            const target = transferTarget
            const crossesRows = target?.visible && target.contains(target.mapFromItem(null, point.x, point.y))
            dropTarget = crossesRows && !shell.companionRunning && (chatRow || shell.canMoveToChat(draggingTab))
                ? { transfer: true } : null
            return
        }
        const location = contentItem.mapFromItem(null, point.x, point.y)
        const row = itemAt(location.x, location.y)
        if (row) {
            dropTarget = row.destinationAt(point)
        } else {
            const nearSplitEdge = LayoutMirroring.enabled ? hit.x <= 48 : hit.x >= width - 48
            dropTarget = nearSplitEdge && !chatRow && shell.canSplitTab(draggingTab)
                ? { split: true } : null
        }
    }

    function finishDrag() {
        const target = dropTarget
        const tab = draggingTab
        cancelDrag()
        if (target?.split) {
            shell.splitWithTab(tab)
        } else if (target?.transfer) {
            if (chatRow)
                shell.returnToTabs(tab)
            else
                shell.moveToChat(tab)
        } else if (target?.groupId > 0)
            shell.changeTabGroup(tab, target.groupId)
        else if (target)
            shell.dragTabTo(tab, target.tabId, target.after)
    }

    function cancelDrag() {
        draggingTab = -1
        dropTarget = null
    }

    Rectangle {
        id: splitDropIndicator
        objectName: "splitDropIndicator"
        visible: !strip.chatRow && strip.draggingTab >= 0 && strip.shell.canSplitTab(strip.draggingTab)
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: strip.dropTarget?.split ? 40 : 28
        height: 32
        radius: theme.radius
        color: strip.dropTarget?.split ? Qt.alpha(theme.accent, 0.28) : Qt.alpha(theme.accent, 0.12)
        border.color: strip.dropTarget?.split ? theme.accent : Qt.alpha(theme.accent, 0.45)
        border.width: strip.dropTarget?.split ? 2 : 1
        z: 5
        Label {
            anchors.centerIn: parent
            text: "◫"
            color: theme.accent
            font.pixelSize: 13
        }
    }

    delegate: Item {
        id: row
        required property int index
        required property int tabId
        required property int groupId
        required property string heading
        required property string ownerChat
        required property bool pinned
        readonly property bool inStrip: ownerChat === strip.ownerChat && (!strip.chatRow || Boolean(ownerChat))
        readonly property var group: strip.shell.tabGroup(groupId)
        readonly property bool startsGroup: inStrip && Boolean(group) && index >= 0 && index < strip.model.count
            && (index === 0 || strip.model.get(index - 1)?.groupId !== groupId)
        readonly property bool showTab: inStrip && !group?.collapsed
        readonly property int tabWidth: Math.min(pinned ? 116 : 158, Math.max(90, Math.floor((strip.width - 128) / 2)))
        readonly property real badgeWidth: Math.min(strip.width < 460 ? 110 : 148, Math.max(52, groupName.advanceWidth + 18))
        width: (startsGroup ? badgeWidth + 4 : 0) + (showTab ? tabWidth + 4 : 0)
        height: strip.height

        function destinationAt(point) {
            const badgeHit = groupBadge.mapFromItem(null, point.x, point.y)
            if (groupBadge.visible && groupBadge.contains(badgeHit))
                return { groupId: groupId }
            return {
                tabId, after: (tabChip.mapFromItem(null, point.x, point.y).x > tabChip.width / 2)
                    !== LayoutMirroring.enabled
            }
        }

        TextMetrics {
            id: groupName
            text: row.group?.name || ""
            font: groupBadge.font
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            ToolButton {
                id: groupBadge
                objectName: "tabGroup-" + row.groupId
                visible: row.startsGroup
                width: row.badgeWidth
                height: 36
                text: row.group?.name || ""
                Accessible.description: row.group?.collapsed ? qsTr("Expand tab group") : qsTr("Collapse tab group")
                padding: 8
                contentItem: Label {
                    text: groupBadge.text
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: theme.radius
                    color: row.group ? Qt.tint(strip.shell.surface, Qt.alpha(row.group.color, 0.24)) : "transparent"
                    border.color: row.group?.color || "transparent"
                    border.width: strip.dropTarget?.groupId === row.groupId ? 2 : 1
                }
                onClicked: strip.shell.updateTabGroup(row.groupId, { collapsed: !row.group.collapsed })
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: strip.shell.openTabGroupOptions(row.groupId, groupBadge)
                }
            }

            Rectangle {
                id: tabChip
                objectName: "tab-" + row.tabId
                visible: row.showTab
                width: row.tabWidth
                height: 36
                radius: theme.radius
                color: row.index === strip.shell.activeIndex ? strip.shell.color : "transparent"
                border.color: strip.dropTarget?.tabId === row.tabId ? theme.accent
                    : row.index === strip.shell.activeIndex ? strip.shell.edge : "transparent"
                opacity: strip.draggingTab === row.tabId ? 0.63 : 1
                Rectangle {
                    visible: Boolean(row.group)
                    color: row.group?.color || "transparent"
                    height: 2
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 3
                    radius: 1
                }
                RowLayout {
                    anchors.fill: parent
                    spacing: 0
                    ToolButton {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        readonly property var previewInfo: strip.shell.tabPreviewInfo(row.tabId)
                        readonly property string statePrefix: (previewInfo.capturingScreen ? "🖥 "
                            : (previewInfo.capturingMic || previewInfo.capturingCamera) ? "● "
                            : previewInfo.muted ? "🔇 "
                            : previewInfo.audible ? "🔊 "
                            : previewInfo.suspended ? "💤 "
                            : "") + (row.pinned ? "📌 " : "")
                        text: row.heading || qsTr("New tab")
                        Accessible.description: row.pinned ? qsTr("Pinned tab") : ""
                        ToolTip.visible: hovered && Boolean(previewInfo.summary)
                        ToolTip.delay: 250
                        ToolTip.text: previewInfo.summary
                        contentItem: Label {
                            text: parent.statePrefix + (row.heading || qsTr("New tab"))
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            verticalAlignment: Text.AlignVCenter
                        }
                        onClicked: strip.shell.selectIndex(row.index)
                        DragHandler {
                            target: null
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onActiveTranslationChanged: if (active) strip.updateDrag(centroid.scenePosition)
                            onGrabChanged: (transition, point) => {
                                if (transition === PointerDevice.GrabExclusive) {
                                    strip.draggingTab = row.tabId
                                    strip.updateDrag(point.scenePosition)
                                } else if (transition === PointerDevice.UngrabExclusive && strip.draggingTab === row.tabId) {
                                    strip.updateDrag(point.scenePosition)
                                    strip.finishDrag()
                                } else if (transition === PointerDevice.CancelGrabExclusive) {
                                    strip.cancelDrag()
                                }
                            }
                        }
                    }
                    ToolButton {
                        visible: !row.pinned
                        text: "×"
                        Accessible.name: qsTr("Close tab")
                        onClicked: strip.shell.closeTab(row.index)
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onClicked: strip.shell.openTabOptions(row.tabId, tabChip)
                }
            }
        }
    }
}
