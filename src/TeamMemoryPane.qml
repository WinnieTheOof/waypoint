import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: pane
    required property var shell
    readonly property var controller: typeof teamMemory !== "undefined" ? teamMemory : null
    readonly property bool privateWindow: Boolean(shell && shell.privateWindow) || Boolean(controller && controller.privateMode)
    readonly property var draft: controller && controller.hasDraft ? controller.currentDraft : null
    property string editingItemId: ""
    property int editingRevision: 0
    property string deletingItemId: ""
    property int deletingRevision: 0
    property string deletingText: ""

    readonly property var categoryOptions: [
        { key: "decision", label: qsTr("Decision") },
        { key: "commitment", label: qsTr("Commitment") },
        { key: "project_update", label: qsTr("Project update") },
        { key: "preference", label: qsTr("Preference") }
    ]
    readonly property var filterCategoryOptions: [
        { key: "", label: qsTr("All categories") }
    ].concat(categoryOptions)

    spacing: 10

    function syncConnectionFields() {
        if (!controller)
            return
        endpointField.text = controller.endpointUrl || ""
        teamIdField.text = controller.teamId || ""
        projectIdField.text = controller.projectId || ""
        optInCheck.checked = Boolean(controller.personalOptIn)
        tokenField.text = ""
    }

    function syncDraftFields() {
        if (!controller || !controller.hasDraft) {
            draftTextArea.text = ""
            draftOwnerField.text = ""
            draftAudienceField.text = ""
            return
        }
        const d = controller.currentDraft
        draftTextArea.text = d.text || ""
        const idx = draftCategoryBox.indexOfValue(d.category || "project_update")
        draftCategoryBox.currentIndex = idx >= 0 ? idx : 2
        draftOwnerField.text = d.owner || ""
        draftAudienceField.text = d.audienceLabel || ""
    }

    Component.onCompleted: {
        syncConnectionFields()
        syncDraftFields()
    }

    Connections {
        target: pane.controller
        function onConnectionChanged() { pane.syncConnectionFields() }
        function onDraftChanged() { pane.syncDraftFields() }
    }

    ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            spacing: 12

            // Separation & privacy boundary banner
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: bannerContent.implicitHeight + 24
                radius: 12
                color: pane.shell.surface
                border.color: pane.shell.edge
                border.width: 1

                ColumnLayout {
                    id: bannerContent
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: qsTr("Team memory")
                            font.pixelSize: 19
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            radius: 8
                            implicitWidth: statusPillLabel.implicitWidth + 14
                            implicitHeight: statusPillLabel.implicitHeight + 6
                            color: pane.controller && pane.controller.connected
                                ? Qt.alpha(theme.accent, 0.2)
                                : Qt.alpha(theme.foreground, 0.1)
                            Label {
                                id: statusPillLabel
                                anchors.centerIn: parent
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                text: pane.controller && pane.controller.connected
                                    ? qsTr("Connected · Manual review required")
                                    : qsTr("Disconnected · Off by default")
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        opacity: 0.85
                        text: qsTr("Team-shared memory is strictly separate from your private profile memory. Automatic publishing is off by default, and raw transcripts, audio, chat logs, local paths, and workspace context are never sent.")
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: Boolean(pane.controller && (pane.controller.lastError || pane.controller.statusMessage))
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: pane.controller && pane.controller.lastError ? "#d9534f" : theme.foreground
                text: pane.controller ? (pane.controller.lastError || pane.controller.statusMessage) : ""
            }

            // Connection & explicit personal opt-in card
            Rectangle {
                Layout.fillWidth: true
                visible: !pane.privateWindow
                implicitHeight: connectionContent.implicitHeight + 24
                radius: 12
                color: pane.shell.surface
                border.color: pane.shell.edge
                border.width: 1

                ColumnLayout {
                    id: connectionContent
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    Label {
                        text: qsTr("Connection and personal opt-in")
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 6

                        Label { text: qsTr("Endpoint URL") }
                        TextField {
                            id: endpointField
                            objectName: "teamMemoryEndpoint"
                            Layout.fillWidth: true
                            placeholderText: qsTr("https://team-memory.example.com")
                            selectByMouse: true
                        }

                        Label { text: qsTr("Team ID") }
                        TextField {
                            id: teamIdField
                            objectName: "teamMemoryTeamId"
                            Layout.fillWidth: true
                            placeholderText: qsTr("team-atlas")
                            selectByMouse: true
                        }

                        Label { text: qsTr("Project ID") }
                        TextField {
                            id: projectIdField
                            objectName: "teamMemoryProjectId"
                            Layout.fillWidth: true
                            placeholderText: qsTr("general")
                            selectByMouse: true
                        }

                        Label { text: qsTr("Session token") }
                        TextField {
                            id: tokenField
                            objectName: "teamMemorySessionToken"
                            Layout.fillWidth: true
                            echoMode: TextInput.Password
                            placeholderText: pane.controller && pane.controller.hasSessionToken
                                ? qsTr("Saved securely (enter a new token to replace)")
                                : qsTr("Enter authenticated session token")
                            selectByMouse: true
                        }
                    }

                    CheckBox {
                        id: optInCheck
                        objectName: "teamMemoryOptIn"
                        Layout.fillWidth: true
                        text: qsTr("Opt in to manual team memory sharing and retrieval for this profile")
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            objectName: "teamMemorySaveConnection"
                            text: qsTr("Save connection")
                            enabled: Boolean(pane.controller && !pane.controller.busy)
                            onClicked: {
                                if (!pane.controller)
                                    return
                                pane.controller.configureConnection(
                                    endpointField.text,
                                    teamIdField.text,
                                    projectIdField.text,
                                    tokenField.text,
                                    false,
                                    optInCheck.checked
                                )
                                tokenField.text = ""
                            }
                        }
                        Button {
                            objectName: "teamMemoryDisconnect"
                            visible: Boolean(pane.controller && (pane.controller.hasSessionToken
                                || pane.controller.personalOptIn || pane.controller.endpointUrl))
                            text: qsTr("Disconnect & clear")
                            onClicked: if (pane.controller) pane.controller.disconnectAndClear()
                        }
                    }
                }
            }

            // Private Draft Review Card
            Rectangle {
                id: draftCard
                objectName: "teamMemoryDraftCard"
                Layout.fillWidth: true
                visible: !pane.privateWindow && Boolean(pane.draft)
                implicitHeight: draftContent.implicitHeight + 24
                radius: 12
                color: pane.shell.surface
                border.color: theme.accent
                border.width: 1

                ColumnLayout {
                    id: draftContent
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            text: qsTr("Private draft review")
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            radius: 8
                            implicitWidth: draftStateBadge.implicitWidth + 12
                            implicitHeight: draftStateBadge.implicitHeight + 4
                            color: Qt.alpha(theme.foreground, 0.12)
                            Label {
                                id: draftStateBadge
                                anchors.centerIn: parent
                                font.pixelSize: 11
                                text: qsTr("Private · Not shared yet")
                            }
                        }
                        Rectangle {
                            radius: 8
                            implicitWidth: draftDestBadge.implicitWidth + 12
                            implicitHeight: draftDestBadge.implicitHeight + 4
                            color: Qt.alpha(theme.accent, 0.18)
                            Label {
                                id: draftDestBadge
                                anchors.centerIn: parent
                                font.pixelSize: 11
                                text: pane.draft ? (pane.draft.audienceLabel || "") : ""
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        visible: Boolean(pane.draft && (pane.draft.needsReview || pane.draft.warning))
                        implicitHeight: draftWarningLabel.implicitHeight + 14
                        radius: 8
                        color: Qt.alpha("#d9534f", 0.16)
                        border.color: Qt.alpha("#d9534f", 0.5)
                        border.width: 1
                        Label {
                            id: draftWarningLabel
                            anchors.fill: parent
                            anchors.margins: 7
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: pane.draft && pane.draft.warning
                                ? pane.draft.warning
                                : qsTr("Review and edit this draft before publishing.")
                        }
                    }

                    Label {
                        text: qsTr("Proposed summary (single-line, max 500 characters)")
                        font.pixelSize: 12
                        opacity: 0.8
                    }

                    TextArea {
                        id: draftTextArea
                        objectName: "teamMemoryDraftText"
                        Layout.fillWidth: true
                        Layout.minimumHeight: 72
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        selectByMouse: true
                        placeholderText: qsTr("Write a concise team-safe summary without local paths or transcript excerpts.")
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 6

                        Label { text: qsTr("Category") }
                        ComboBox {
                            id: draftCategoryBox
                            objectName: "teamMemoryDraftCategory"
                            Layout.fillWidth: true
                            model: pane.categoryOptions
                            textRole: "label"
                            valueRole: "key"
                        }

                        Label { text: qsTr("Owner") }
                        TextField {
                            id: draftOwnerField
                            objectName: "teamMemoryDraftOwner"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Optional owner name")
                            selectByMouse: true
                        }

                        Label { text: qsTr("Audience label") }
                        TextField {
                            id: draftAudienceField
                            objectName: "teamMemoryDraftAudience"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Team · team-id · project-id · category")
                            selectByMouse: true
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        font.pixelSize: 12
                        opacity: 0.75
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: pane.draft
                            ? qsTr("Source ref: %1 · Confidence: %2%")
                                .arg(pane.draft.sourceRef || "")
                                .arg(Math.round((pane.draft.confidence || 0) * 100))
                            : ""
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            objectName: "teamMemoryUpdateDraft"
                            text: qsTr("Apply edits")
                            enabled: Boolean(pane.controller && !pane.controller.busy)
                            onClicked: {
                                if (!pane.controller)
                                    return
                                pane.controller.updateDraft(
                                    draftTextArea.text,
                                    draftCategoryBox.currentValue || "project_update",
                                    draftOwnerField.text,
                                    draftAudienceField.text
                                )
                            }
                        }
                        Button {
                            objectName: "teamMemoryConfirmPublish"
                            highlighted: true
                            text: qsTr("Confirm & publish to team")
                            enabled: Boolean(pane.controller && !pane.controller.busy && pane.controller.connected)
                            onClicked: {
                                if (!pane.controller)
                                    return
                                if (pane.controller.updateDraft(
                                    draftTextArea.text,
                                    draftCategoryBox.currentValue || "project_update",
                                    draftOwnerField.text,
                                    draftAudienceField.text
                                )) {
                                    pane.controller.confirmPublishDraft()
                                }
                            }
                        }
                        Button {
                            objectName: "teamMemoryDiscardDraft"
                            text: qsTr("Discard draft")
                            enabled: Boolean(pane.controller && !pane.controller.busy)
                            onClicked: if (pane.controller) pane.controller.discardDraft()
                        }
                    }
                }
            }

            // Shared Team Insights list
            Rectangle {
                Layout.fillWidth: true
                visible: !pane.privateWindow
                implicitHeight: sharedContent.implicitHeight + 24
                radius: 12
                color: pane.shell.surface
                border.color: pane.shell.edge
                border.width: 1

                ColumnLayout {
                    id: sharedContent
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    Label {
                        text: qsTr("Shared team insights")
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        TextField {
                            id: searchField
                            objectName: "teamMemorySearch"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Search team-shared insights")
                            selectByMouse: true
                            onAccepted: if (pane.controller) pane.controller.refreshItems(text, filterCategoryBox.currentValue || "")
                        }
                        ComboBox {
                            id: filterCategoryBox
                            objectName: "teamMemoryCategoryFilter"
                            model: pane.filterCategoryOptions
                            textRole: "label"
                            valueRole: "key"
                        }
                        Button {
                            objectName: "teamMemoryRefresh"
                            text: qsTr("Refresh")
                            enabled: Boolean(pane.controller && pane.controller.connected && !pane.controller.busy)
                            onClicked: if (pane.controller) pane.controller.refreshItems(searchField.text, filterCategoryBox.currentValue || "")
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: !pane.controller || pane.controller.sharedItems.length === 0
                        wrapMode: Text.Wrap
                        opacity: 0.75
                        text: pane.controller && pane.controller.connected
                            ? qsTr("No shared team insights loaded yet. Click Refresh to search your team scope.")
                            : qsTr("Connect and opt in above to search team-shared insights.")
                    }

                    Repeater {
                        model: pane.controller ? pane.controller.sharedItems : []
                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: itemCardCol.implicitHeight + 20
                            radius: 10
                            color: Qt.tint(pane.shell.surface, Qt.alpha(theme.foreground, 0.03))
                            border.color: pane.shell.edge
                            border.width: 1

                            ColumnLayout {
                                id: itemCardCol
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 6

                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Rectangle {
                                        radius: 8
                                        implicitWidth: audiencePill.implicitWidth + 12
                                        implicitHeight: audiencePill.implicitHeight + 4
                                        color: Qt.alpha(theme.accent, 0.2)
                                        Label {
                                            id: audiencePill
                                            anchors.centerIn: parent
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                            textFormat: Text.PlainText
                                            text: qsTr("Team-shared · %1").arg(modelData.audienceLabel || "")
                                        }
                                    }
                                    Label {
                                        font.pixelSize: 11
                                        opacity: 0.75
                                        textFormat: Text.PlainText
                                        text: qsTr("Rev %1 · %2").arg(modelData.revision || 1).arg(modelData.owner || "")
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    text: modelData.text || ""
                                }

                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Button {
                                        text: qsTr("Correct")
                                        enabled: Boolean(pane.controller && !pane.controller.busy)
                                        onClicked: {
                                            pane.editingItemId = modelData.id || ""
                                            pane.editingRevision = modelData.revision || 1
                                            correctTextArea.text = modelData.text || ""
                                            correctDialog.open()
                                        }
                                    }
                                    Button {
                                        text: qsTr("Delete")
                                        enabled: Boolean(pane.controller && !pane.controller.busy)
                                        onClicked: {
                                            pane.deletingItemId = modelData.id || ""
                                            pane.deletingRevision = modelData.revision || 1
                                            pane.deletingText = modelData.text || ""
                                            deleteItemDialog.open()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Item {
        visible: false
        Layout.preferredHeight: 0

        Dialog {
            id: correctDialog
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(460, pane.shell.width - 30)
            modal: true
            title: qsTr("Correct team insight")
            standardButtons: Dialog.Save | Dialog.Cancel
            background: Rectangle {
                radius: 16
                color: pane.shell.surface
                border.color: pane.shell.edge
                border.width: 1
            }
            ColumnLayout {
                width: parent.width
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Update this shared insight. Local paths, transcripts, and sensitive terms are blocked.")
                }
                TextArea {
                    id: correctTextArea
                    Layout.fillWidth: true
                    Layout.minimumHeight: 80
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    selectByMouse: true
                }
            }
            onAccepted: {
                if (pane.controller)
                    pane.controller.correctItem(pane.editingItemId, pane.editingRevision, correctTextArea.text)
            }
        }

        Dialog {
            id: deleteItemDialog
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(440, pane.shell.width - 30)
            modal: true
            title: qsTr("Delete team insight")
            standardButtons: Dialog.Yes | Dialog.No
            background: Rectangle {
                radius: 16
                color: pane.shell.surface
                border.color: pane.shell.edge
                border.width: 1
            }
            Label {
                width: parent.width
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: qsTr("Remove “%1” from team-shared memory?").arg(pane.deletingText)
            }
            onAccepted: {
                if (pane.controller)
                    pane.controller.deleteItem(pane.deletingItemId, pane.deletingRevision)
            }
        }
    }
}
