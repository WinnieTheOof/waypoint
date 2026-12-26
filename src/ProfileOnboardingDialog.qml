import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "profileOnboardingDialog"
    property var onboarding: typeof profileOnboarding !== "undefined" ? profileOnboarding : null
    property var shell: null
    property bool privateWindow: false
    signal profileSaved()

    readonly property string phase: onboarding ? onboarding.phase : "idle"
    readonly property var currentQuestion: {
        if (!onboarding || !onboarding.questions || onboarding.questions.length === 0)
            return null
        const idx = Math.max(0, Math.min(onboarding.currentStep, onboarding.questions.length - 1))
        return onboarding.questions[idx]
    }
    readonly property var userDraftItems: onboarding
        ? onboarding.draftItems.filter(entry => entry.source === "user") : []
    readonly property var suggestedDraftItems: onboarding
        ? onboarding.draftItems.filter(entry => entry.source === "suggestion") : []

    anchors.centerIn: parent
    width: Math.min(600, Math.max(340, (shell ? shell.width : (parent ? parent.width : 620)) - 30))
    height: Math.min(680, Math.max(360, (shell ? shell.height : (parent ? parent.height : 640)) - 30))
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: {
        if (phase === "preview")
            return qsTr("Your starter profile")
        if (phase === "disclosure" || phase === "drafting")
            return qsTr("Draft starter profile")
        if (phase === "questions")
            return qsTr("Get to know me")
        return qsTr("Personalize Waypoint")
    }

    background: Rectangle {
        radius: 16
        color: dialog.shell ? dialog.shell.surface : palette.window
        border.width: 1
        border.color: dialog.shell ? dialog.shell.edge : palette.mid
    }

    function openOffer() {
        if (privateWindow || !onboarding || !onboarding.available)
            return false
        if (!onboarding.beginOffer())
            return false
        open()
        return true
    }

    function openInterview() {
        if (privateWindow || !onboarding || !onboarding.available)
            return false
        if (!onboarding.beginInterview())
            return false
        syncAnswerField()
        open()
        return true
    }

    function syncAnswerField() {
        if (!currentQuestion || !onboarding) {
            answerField.text = ""
            return
        }
        const saved = onboarding.answerFor(currentQuestion.id)
        if (answerField.text !== saved)
            answerField.text = saved
    }

    onRejected: {
        if (onboarding && onboarding.phase !== "idle")
            onboarding.cancel()
    }

    Connections {
        target: dialog.onboarding
        function onChanged() {
            if (dialog.phase === "questions")
                dialog.syncAnswerField()
        }
        function onSaved() {
            dialog.profileSaved()
            dialog.close()
        }
        function onDismissed() {
            if (dialog.visible)
                dialog.close()
        }
    }

    contentItem: ColumnLayout {
        spacing: 12

        // Phase 1: Offer after initial provider setup
        ColumnLayout {
            visible: dialog.phase === "offer"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: qsTr("Answer up to four quick questions so Waypoint can draft a starter profile for your companions. You’ll review and edit everything before anything is saved.")
                wrapMode: Text.Wrap
            }

            Frame {
                Layout.fillWidth: true
                padding: 12
                background: Rectangle {
                    radius: 10
                    color: Qt.alpha(typeof theme !== "undefined" ? theme.accent : palette.highlight, 0.1)
                    border.width: 1
                    border.color: Qt.alpha(typeof theme !== "undefined" ? theme.accent : palette.highlight, 0.35)
                }
                contentItem: ColumnLayout {
                    spacing: 6
                    Label {
                        Layout.fillWidth: true
                        font.weight: Font.DemiBold
                        text: qsTr("Private and under your control")
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Active provider: %1. Only your answers from this setup are sent, and nothing is written to Memory until you confirm.").arg(dialog.onboarding ? dialog.onboarding.activeProviderName : "")
                        wrapMode: Text.Wrap
                        opacity: 0.88
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("You can run “Get to know me” anytime later from Memory or Skills.")
                        wrapMode: Text.Wrap
                        opacity: 0.78
                        font.pixelSize: 12
                    }
                }
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    objectName: "skipProfileOnboarding"
                    text: qsTr("Skip for now")
                    onClicked: dialog.reject()
                }
                Button {
                    objectName: "startProfileOnboarding"
                    text: qsTr("Personalize Waypoint")
                    highlighted: true
                    onClicked: {
                        if (dialog.onboarding) {
                            dialog.onboarding.beginInterview()
                            dialog.syncAnswerField()
                            answerField.forceActiveFocus()
                        }
                    }
                }
            }
        }

        // Phase 2: One question at a time
        ColumnLayout {
            visible: dialog.phase === "questions"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: dialog.onboarding
                        ? qsTr("Question %1 of %2").arg(dialog.onboarding.currentStep + 1).arg(dialog.onboarding.questions.length)
                        : ""
                    font.pixelSize: 12
                    opacity: 0.75
                }
                Item { Layout.fillWidth: true }
                Label {
                    visible: Boolean(dialog.onboarding && dialog.onboarding.isRerun)
                    text: qsTr("Updating existing profile notes")
                    font.pixelSize: 12
                    opacity: 0.75
                }
            }

            Label {
                objectName: "onboardingQuestionTitle"
                Layout.fillWidth: true
                text: dialog.currentQuestion ? dialog.currentQuestion.title : ""
                font.pixelSize: 17
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }

            Label {
                Layout.fillWidth: true
                text: dialog.currentQuestion ? dialog.currentQuestion.helper : ""
                wrapMode: Text.Wrap
                opacity: 0.8
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 110
                contentWidth: availableWidth
                clip: true
                TextArea {
                    id: answerField
                    objectName: "onboardingAnswerField"
                    placeholderText: dialog.currentQuestion ? dialog.currentQuestion.placeholder : ""
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    onTextChanged: {
                        if (length > 600)
                            remove(600, length)
                        if (dialog.onboarding && dialog.currentQuestion)
                            dialog.onboarding.setAnswer(dialog.currentQuestion.id, text)
                    }
                }
            }

            Label {
                visible: Boolean(dialog.onboarding && dialog.onboarding.errorMessage)
                Layout.fillWidth: true
                text: dialog.onboarding ? dialog.onboarding.errorMessage : ""
                wrapMode: Text.Wrap
                color: typeof theme !== "undefined" ? theme.accent : palette.highlight
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Button {
                    objectName: "onboardingBackButton"
                    text: qsTr("Back")
                    enabled: Boolean(dialog.onboarding && dialog.onboarding.currentStep > 0)
                    onClicked: {
                        if (dialog.onboarding) {
                            dialog.onboarding.previousStep()
                            dialog.syncAnswerField()
                            answerField.forceActiveFocus()
                        }
                    }
                }
                Button {
                    objectName: "onboardingSkipQuestionButton"
                    text: qsTr("Skip question")
                    onClicked: {
                        if (dialog.onboarding) {
                            dialog.onboarding.skipCurrentStep()
                            dialog.syncAnswerField()
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                Button {
                    objectName: "onboardingFinishEarlyButton"
                    text: qsTr("Finish early")
                    visible: Boolean(dialog.onboarding && dialog.onboarding.currentStep + 1 < dialog.onboarding.questions.length)
                    enabled: Boolean(dialog.onboarding && dialog.onboarding.hasAnyAnswer)
                    onClicked: {
                        if (dialog.onboarding)
                            dialog.onboarding.finishEarly()
                    }
                }
                Button {
                    objectName: "onboardingNextButton"
                    text: dialog.onboarding && dialog.onboarding.currentStep + 1 >= dialog.onboarding.questions.length
                        ? qsTr("Continue") : qsTr("Next")
                    highlighted: true
                    onClicked: {
                        if (dialog.onboarding) {
                            dialog.onboarding.nextStep()
                            dialog.syncAnswerField()
                        }
                    }
                }
            }
        }

        // Phase 3: Explicit provider disclosure before the first AI request
        ColumnLayout {
            visible: dialog.phase === "disclosure"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            Frame {
                Layout.fillWidth: true
                padding: 12
                background: Rectangle {
                    radius: 10
                    color: Qt.alpha(typeof theme !== "undefined" ? theme.accent : palette.highlight, 0.1)
                    border.width: 1
                    border.color: Qt.alpha(typeof theme !== "undefined" ? theme.accent : palette.highlight, 0.35)
                }
                contentItem: ColumnLayout {
                    spacing: 6
                    Label {
                        objectName: "onboardingProviderDisclosure"
                        Layout.fillWidth: true
                        font.weight: Font.DemiBold
                        text: qsTr("Your answers will be sent to %1 to draft your starter profile.").arg(dialog.onboarding ? dialog.onboarding.activeProviderName : "")
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Page contents, browsing history, and unrelated conversations are never included in this request.")
                        wrapMode: Text.Wrap
                        opacity: 0.88
                    }
                    Label {
                        visible: Boolean(dialog.onboarding && dialog.onboarding.isRerun)
                        Layout.fillWidth: true
                        text: qsTr("Your existing profile notes are also included so unrelated entries stay preserved.")
                        wrapMode: Text.Wrap
                        opacity: 0.82
                        font.pixelSize: 12
                    }
                }
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80
                contentWidth: availableWidth
                clip: true
                ColumnLayout {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: dialog.onboarding ? dialog.onboarding.questions : []
                        delegate: ColumnLayout {
                            required property var modelData
                            readonly property string answerValue: dialog.onboarding ? dialog.onboarding.answerFor(modelData.id).trim() : ""
                            visible: answerValue.length > 0
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: modelData.label
                                font.weight: Font.DemiBold
                                font.pixelSize: 12
                                opacity: 0.78
                            }
                            Label {
                                Layout.fillWidth: true
                                text: answerValue
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }

            Label {
                objectName: "onboardingErrorLabel"
                visible: Boolean(dialog.onboarding && dialog.onboarding.errorMessage)
                Layout.fillWidth: true
                text: dialog.onboarding ? dialog.onboarding.errorMessage : ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: typeof theme !== "undefined" ? theme.accent : palette.highlight
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Button {
                    text: qsTr("Back")
                    onClicked: {
                        if (dialog.onboarding) {
                            dialog.onboarding.previousStep()
                            dialog.syncAnswerField()
                        }
                    }
                }
                Button {
                    text: qsTr("Cancel")
                    onClicked: dialog.reject()
                }
                Item { Layout.fillWidth: true }
                Button {
                    objectName: "onboardingPreviewDirectButton"
                    text: qsTr("Review without AI")
                    onClicked: {
                        if (dialog.onboarding)
                            dialog.onboarding.buildLocalPreview()
                    }
                }
                Button {
                    objectName: "onboardingDraftWithAiButton"
                    text: qsTr("Draft with %1").arg(dialog.onboarding ? dialog.onboarding.activeProviderName : "")
                    highlighted: true
                    enabled: Boolean(dialog.onboarding && dialog.onboarding.hasAnyAnswer && !dialog.onboarding.busy)
                    onClicked: {
                        if (dialog.onboarding)
                            dialog.onboarding.requestDraft()
                    }
                }
            }
        }

        // Phase 4: Drafting in progress
        ColumnLayout {
            visible: dialog.phase === "drafting"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            Item { Layout.fillHeight: true }
            BusyIndicator {
                Layout.alignment: Qt.AlignHCenter
                running: dialog.phase === "drafting"
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                font.weight: Font.DemiBold
                text: qsTr("Drafting your starter profile with %1…").arg(dialog.onboarding ? dialog.onboarding.activeProviderName : "")
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                opacity: 0.75
                text: dialog.onboarding && dialog.onboarding.activity ? dialog.onboarding.activity : qsTr("Only your onboarding answers were sent.")
                wrapMode: Text.Wrap
            }
            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    objectName: "onboardingCancelDraftButton"
                    text: qsTr("Cancel")
                    onClicked: dialog.reject()
                }
            }
        }

        // Phase 5: Editable "Your starter profile" preview
        ColumnLayout {
            visible: dialog.phase === "preview"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            Label {
                visible: Boolean(dialog.onboarding && dialog.onboarding.summary)
                Layout.fillWidth: true
                text: dialog.onboarding ? dialog.onboarding.summary : ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                opacity: 0.88
            }

            ScrollView {
                id: previewScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 120
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    width: previewScroll.availableWidth
                    spacing: 12

                    // Direct user answers section
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("From your answers")
                            font.weight: Font.DemiBold
                        }
                        Label {
                            visible: dialog.userDraftItems.length === 0
                            Layout.fillWidth: true
                            text: qsTr("No direct items remaining.")
                            opacity: 0.7
                        }
                        Repeater {
                            model: dialog.userDraftItems
                            delegate: Frame {
                                required property var modelData
                                Layout.fillWidth: true
                                padding: 8
                                background: Rectangle {
                                    radius: 8
                                    color: Qt.alpha(typeof theme !== "undefined" ? theme.foreground : palette.text, 0.04)
                                    border.width: 1
                                    border.color: Qt.alpha(typeof theme !== "undefined" ? theme.foreground : palette.text, 0.14)
                                }
                                contentItem: ColumnLayout {
                                    spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            text: modelData.label
                                            font.weight: Font.DemiBold
                                            font.pixelSize: 12
                                        }
                                        Label {
                                            text: qsTr("Your answer")
                                            font.pixelSize: 11
                                            opacity: 0.72
                                        }
                                        Item { Layout.fillWidth: true }
                                        Button {
                                            objectName: "onboardingRemoveItem-" + modelData.id
                                            text: qsTr("Remove")
                                            flat: true
                                            onClicked: dialog.onboarding.removeItem(modelData.id)
                                        }
                                    }
                                    TextField {
                                        objectName: "onboardingItemValue-" + modelData.id
                                        Layout.fillWidth: true
                                        text: modelData.value
                                        onTextEdited: dialog.onboarding.updateItemValue(modelData.id, text)
                                    }
                                }
                            }
                        }
                    }

                    // AI-suggested preferences section
                    ColumnLayout {
                        visible: dialog.suggestedDraftItems.length > 0
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Suggested preferences")
                            font.weight: Font.DemiBold
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Suggested by %1 — review, edit, or remove before saving.").arg(dialog.onboarding && dialog.onboarding.draftedWithProvider ? dialog.onboarding.draftedWithProvider : (dialog.onboarding ? dialog.onboarding.activeProviderName : ""))
                            font.pixelSize: 12
                            opacity: 0.78
                            wrapMode: Text.Wrap
                        }
                        Repeater {
                            model: dialog.suggestedDraftItems
                            delegate: Frame {
                                required property var modelData
                                Layout.fillWidth: true
                                padding: 8
                                background: Rectangle {
                                    radius: 8
                                    color: Qt.alpha(typeof theme !== "undefined" ? theme.accent : palette.highlight, 0.08)
                                    border.width: 1
                                    border.color: Qt.alpha(typeof theme !== "undefined" ? theme.accent : palette.highlight, 0.3)
                                }
                                contentItem: ColumnLayout {
                                    spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label {
                                            text: modelData.label
                                            font.weight: Font.DemiBold
                                            font.pixelSize: 12
                                        }
                                        Label {
                                            text: qsTr("Suggested")
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                            color: typeof theme !== "undefined" ? theme.accent : palette.highlight
                                        }
                                        Item { Layout.fillWidth: true }
                                        Button {
                                            objectName: "onboardingRemoveItem-" + modelData.id
                                            text: qsTr("Remove")
                                            flat: true
                                            onClicked: dialog.onboarding.removeItem(modelData.id)
                                        }
                                    }
                                    TextField {
                                        objectName: "onboardingItemValue-" + modelData.id
                                        Layout.fillWidth: true
                                        text: modelData.value
                                        onTextEdited: dialog.onboarding.updateItemValue(modelData.id, text)
                                    }
                                }
                            }
                        }
                    }

                    // Existing notes comparison on rerun
                    Frame {
                        visible: Boolean(dialog.onboarding && dialog.onboarding.isRerun)
                        Layout.fillWidth: true
                        padding: 10
                        background: Rectangle {
                            radius: 8
                            color: Qt.alpha(typeof theme !== "undefined" ? theme.foreground : palette.text, 0.03)
                            border.width: 1
                            border.color: Qt.alpha(typeof theme !== "undefined" ? theme.foreground : palette.text, 0.16)
                        }
                        contentItem: ColumnLayout {
                            spacing: 6
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Existing profile notes")
                                font.weight: Font.DemiBold
                            }
                            Label {
                                visible: Boolean(dialog.onboarding && dialog.onboarding.preservedExistingNotes)
                                Layout.fillWidth: true
                                text: qsTr("Unrelated notes below will be kept unchanged:")
                                font.pixelSize: 12
                                opacity: 0.78
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "onboardingPreservedNotes"
                                visible: Boolean(dialog.onboarding && dialog.onboarding.preservedExistingNotes)
                                Layout.fillWidth: true
                                text: dialog.onboarding ? dialog.onboarding.preservedExistingNotes : ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Label {
                                visible: Boolean(dialog.onboarding && dialog.onboarding.previousStarterProfile)
                                Layout.fillWidth: true
                                text: qsTr("Previous starter profile (replaced on save):")
                                font.pixelSize: 12
                                opacity: 0.78
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "onboardingPreviousStarter"
                                visible: Boolean(dialog.onboarding && dialog.onboarding.previousStarterProfile)
                                Layout.fillWidth: true
                                text: dialog.onboarding ? dialog.onboarding.previousStarterProfile : ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                                opacity: 0.8
                            }
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Nothing is written to Memory until you confirm. You can edit or delete this anytime in Memory → All companions.")
                font.pixelSize: 12
                opacity: 0.78
                wrapMode: Text.Wrap
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Button {
                    text: qsTr("Back")
                    onClicked: {
                        if (dialog.onboarding) {
                            dialog.onboarding.previousStep()
                            dialog.syncAnswerField()
                        }
                    }
                }
                Button {
                    objectName: "onboardingDiscardButton"
                    text: qsTr("Discard draft")
                    onClicked: dialog.reject()
                }
                Item { Layout.fillWidth: true }
                Button {
                    objectName: "onboardingSaveButton"
                    text: qsTr("Save to Memory")
                    highlighted: true
                    enabled: Boolean(dialog.onboarding && dialog.onboarding.hasIncludedItems)
                    onClicked: {
                        if (dialog.onboarding)
                            dialog.onboarding.confirmSave()
                    }
                }
            }
        }
    }
}
