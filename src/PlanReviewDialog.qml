import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    required property var shell
    property var run: null
    property bool requestMode: false
    property string notice: ""
    anchors.centerIn: parent
    width: Math.min(580, shell.width - 30)
    title: requestMode ? qsTr("Revise plan with AI") : qsTr("Edit plan")
    modal: true
    onClosed: {
        run = null
        roster.clear()
    }

    function showFor(plan, askCompanion) {
        if (plan?.phase !== "approval")
            return
        run = plan
        requestMode = askCompanion
        notice = ""
        revision.clear()
        overview.text = plan.summary
        roster.clear()
        if (!requestMode) {
            for (const entry of plan.assignments)
                roster.append({ workerName: entry.name, objective: entry.objective, address: entry.url })
        }
        open()
        if (requestMode)
            revision.forceActiveFocus()
    }

    function save() {
        if (requestMode) {
            if (run?.requestRevision(revision.text))
                close()
            return
        }
        const entries = []
        for (let i = 0; i < assignments.count; i++)
            entries.push(assignments.itemAt(i).draft())
        if (run?.replacePlan(overview.text, entries))
            close()
        else
            notice = qsTr("Give each worker a name, an objective, and a valid HTTP or HTTPS address.")
    }

    ListModel { id: roster }

    ColumnLayout {
        width: parent.width
        spacing: 8

        Label {
            visible: !dialog.requestMode
            Layout.fillWidth: true
            text: qsTr("Changing an objective or starting page restarts that worker.")
            wrapMode: Text.Wrap
        }

        ScrollView {
            visible: !dialog.requestMode
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(365, Math.max(140, dialog.shell.height - 230))
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: parent.width
                spacing: 10

                Label { text: qsTr("Plan overview") }
                TextArea {
                    id: overview
                    objectName: "planOverview"
                    Layout.fillWidth: true
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    onTextChanged: if (length > 8000) remove(8000, length)
                }

                Repeater {
                    id: assignments
                    model: roster
                    delegate: ColumnLayout {
                        required property int index
                        required property string workerName
                        required property string objective
                        required property string address
                        Layout.fillWidth: true

                        function draft() {
                            return { name: nameField.text, objective: objectiveField.text, url: addressField.text.trim() }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Worker %1").arg(index + 1)
                                font.weight: Font.DemiBold
                            }
                            Button {
                                objectName: "removePlanWorker-" + index
                                visible: roster.count > 2
                                text: qsTr("Remove worker")
                                onClicked: roster.remove(index)
                            }
                        }
                        TextField {
                            id: nameField
                            objectName: "planWorkerName-" + index
                            Layout.fillWidth: true
                            placeholderText: qsTr("Worker name")
                            Accessible.name: placeholderText
                            text: workerName
                            maximumLength: 80
                        }
                        TextField {
                            id: addressField
                            objectName: "planWorkerAddress-" + index
                            Layout.fillWidth: true
                            placeholderText: qsTr("Starting page")
                            Accessible.name: placeholderText
                            text: address
                            maximumLength: 2000
                            inputMethodHints: Qt.ImhUrlCharactersOnly
                        }
                        TextArea {
                            id: objectiveField
                            objectName: "planWorkerObjective-" + index
                            Layout.fillWidth: true
                            placeholderText: qsTr("What this worker should find")
                            Accessible.name: placeholderText
                            text: objective
                            textFormat: TextEdit.PlainText
                            wrapMode: TextEdit.Wrap
                            onTextChanged: if (length > 2400) remove(2400, length)
                        }
                    }
                }

                Button {
                    objectName: "addPlanWorker"
                    visible: roster.count < 3
                    text: qsTr("Add worker")
                    onClicked: roster.append({ workerName: "", objective: "", address: "" })
                }
            }
        }

        TextArea {
            id: revision
            objectName: "planRevision"
            visible: dialog.requestMode
            Layout.fillWidth: true
            Layout.preferredHeight: 105
            placeholderText: qsTr("What should change in this plan?")
            Accessible.name: placeholderText
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            onTextChanged: if (length > 4000) remove(4000, length)
        }

        Label {
            visible: Boolean(text)
            Layout.fillWidth: true
            text: dialog.notice
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            Button { text: qsTr("Cancel"); onClicked: dialog.close() }
            Button {
                objectName: "savePlanRevision"
                text: dialog.requestMode ? qsTr("Request revision") : qsTr("Save plan")
                enabled: dialog.run?.phase === "approval" && (!dialog.requestMode || Boolean(revision.text.trim()))
                onClicked: dialog.save()
            }
        }
    }
}
