import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: card
    required property var run
    required property var shell
    property int selectedWorker: -1
    readonly property var requests: run?.requests || []
    readonly property var current: requests.find(item => item.index === selectedWorker) || requests[0] || null
    readonly property string requestKey: current ? [run.runKey, current.index, current.serial].join("/") : ""
    readonly property bool manual: current?.request.kind === "manual_step"
    readonly property bool approval: current?.request.kind === "control"
    spacing: 5
    visible: Boolean(current)
    onRequestKeyChanged: reply?.clear()

    ComboBox {
        objectName: "workerRequestSelector"
        Layout.fillWidth: true
        visible: card.requests.length > 1
        model: card.requests
        textRole: "name"
        currentIndex: card.requests.findIndex(item => item.index === card.current?.index)
        onActivated: card.selectedWorker = card.requests[currentIndex].index
    }

    Label {
        Layout.fillWidth: true
        visible: card.requests.length === 1
        text: card.current?.name || ""
        textFormat: Text.PlainText
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }

    ScrollView {
        id: messageView
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(115, message.implicitHeight)
        contentWidth: availableWidth
        contentHeight: message.implicitHeight
        clip: true
        Label {
            id: message
            objectName: "workerRequestMessage"
            width: messageView.availableWidth
            text: card.current?.request.message || ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }

    Label {
        Layout.fillWidth: true
        visible: card.approval
        text: card.current?.request.page || ""
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
    }

    TextField {
        id: reply
        objectName: "workerRequestReply"
        Layout.fillWidth: true
        visible: !card.manual && !card.approval
        placeholderText: qsTr("Reply to worker")
        maximumLength: 800
    }

    Flow {
        Layout.fillWidth: true
        spacing: 4
        Button {
            objectName: "openWorkerRequestTab"
            enabled: (card.current?.tabId ?? -1) >= 0
            text: qsTr("Open worker tab")
            onClicked: card.shell.chooseTab(card.current.tabId)
        }
        Button {
            objectName: "answerWorkerRequest"
            enabled: Boolean(card.current) && (card.manual || card.approval || Boolean(reply.text.trim()))
            text: card.approval ? qsTr("Approve action") : card.manual ? qsTr("Continue worker") : qsTr("Send reply")
            onClicked: card.run.answerRequest(card.current.index, card.current.serial, reply.text)
        }
        Button {
            objectName: "declineWorkerControl"
            visible: card.approval
            text: qsTr("Decline action")
            onClicked: card.run.declineControl(card.current.index, card.current.serial)
        }
        Button {
            objectName: "skipWorkerRequest"
            text: qsTr("Skip worker")
            onClicked: card.run.skipRequest(card.current.index, card.current.serial)
        }
    }
}
