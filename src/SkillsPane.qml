import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: pane
    required property var shell
    required property var scopes
    property var selected: null
    property string notice: ""
    readonly property var modes: ["ask", "research", "delegate", "operate", "auto"]
    readonly property var starters: [
        { title: qsTr("Get to know me"), category: qsTr("Onboarding"), mode: "ask", builtInAction: "onboarding",
            goal: qsTr("Answer up to four short questions to draft an editable starter profile for your companions. Nothing is saved to Memory until you review and confirm.") },
        { title: qsTr("Compare education store deals"), category: qsTr("Shopping"), mode: "operate",
            goal: qsTr("Open the store I name (pause with a manual step if I need to sign in first), apply my budget and spec filters, save each matching deal with price, CPU, RAM, storage, and display details, and finish with a ranked comparison table.") },
        { title: qsTr("Sync course deadlines to calendar"), category: qsTr("Productivity"), mode: "operate",
            goal: qsTr("Open my Moodle or course calendar page (pause for login if needed), save every upcoming exam, quiz, and assignment deadline as a structured calendar event with ISO date, time, course, and link, and prepare them for .ics export or Google Calendar.") },
        { title: qsTr("Compare products"), category: qsTr("Shopping"), mode: "delegate",
            goal: qsTr("Ask what I am buying, where I can buy it, and which constraints matter. Compare exact models and availability across the sites I approve. Show price, shipping, relevant specifications, and direct source links in a table. Mark unknown costs and explain which option best fits the constraints.") },
        { title: qsTr("Research a decision"), category: qsTr("Research"), mode: "research",
            goal: qsTr("Ask what decision I need to make and when. Identify credible primary sources, compare the options, and distinguish confirmed facts from assumptions. End with the trade-offs, open questions, and links.") },
        { title: qsTr("Turn notes into actions"), category: qsTr("Writing"), mode: "ask",
            goal: qsTr("Use the notes I attach. Distill decisions, action items, stated owners and dates, and unresolved questions. Leave unstated details blank and organize the result so I can check it against the notes.") }
    ]
    readonly property var entries: {
        const source = catalog.currentIndex === 1 ? starters : workspace.workflows
        const query = filter.text.trim().toLowerCase()
        return query ? source.filter(entry => [entry.title, entry.goal, entry.scope || entry.category || ""]
            .some(text => text.toLowerCase().includes(query))) : source
    }
    spacing: 8

    function reset() {
        catalog.currentIndex = workspace.workflows.length ? 0 : 1
        filter.clear()
        selected = null
        notice = ""
    }

    function edit(entry) {
        editor.skillId = entry?.id || ""
        titleField.text = entry?.title || ""
        instructions.text = entry?.goal || ""
        mode.currentIndex = Math.max(0, modes.indexOf(entry?.mode || "ask"))
        scope.currentIndex = Math.max(0, scope.indexOfValue(entry?.scope ?? workspace.selectedCompanion))
        editor.notice = ""
        editor.open()
    }

    function canUse(entry) {
        return entry && (!entry.scope || entry.scope === workspace.selectedCompanion)
    }

    RowLayout {
        Layout.fillWidth: true
        ComboBox {
            id: catalog
            objectName: "skillCatalog"
            model: [qsTr("Saved skills"), qsTr("Starter skills")]
            onActivated: pane.selected = null
        }
        TextField {
            id: filter
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            placeholderText: qsTr("Find a skill")
        }
        Button {
            objectName: "newSkill"
            text: qsTr("New skill")
            onClicked: pane.edit(null)
        }
    }

    Label {
        Layout.fillWidth: true
        visible: catalog.currentIndex === 1 && !workspace.workflows.length && !filter.text
        text: qsTr("Choose a starter skill to review its steps or save your own version.")
        wrapMode: Text.Wrap
    }

    ListView {
        objectName: "skillList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 65
        Layout.preferredHeight: 145
        clip: true
        model: pane.entries
        delegate: ItemDelegate {
            required property var modelData
            objectName: "skillRow"
            width: ListView.view.width
            text: modelData.title + " · " + (modelData.scope || modelData.category || qsTr("All companions"))
            highlighted: (pane.selected?.id || pane.selected?.title) === (modelData.id || modelData.title)
            onClicked: {
                pane.selected = modelData
                pane.notice = ""
            }
        }
        Label { visible: pane.entries.length === 0; text: qsTr("No matching skills.") }
    }

    ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: 175
        contentWidth: availableWidth
        visible: Boolean(pane.selected)
        clip: true
        TextArea {
            text: pane.selected?.goal || ""
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
        }
    }

    Flow {
        visible: Boolean(pane.selected)
        Layout.fillWidth: true
        spacing: 4
        Button {
            objectName: "useSkill"
            text: pane.selected?.builtInAction === "onboarding" ? qsTr("Start setup") : qsTr("Use skill")
            enabled: pane.selected?.builtInAction === "onboarding"
                ? !pane.shell.privateWindow
                : (pane.canUse(pane.selected) && !pane.shell.companionRunning)
            onClicked: {
                if (pane.selected?.builtInAction === "onboarding")
                    pane.shell.openProfileOnboarding(false)
                else
                    pane.shell.useSkill(pane.selected)
            }
        }
        Button {
            objectName: "editSkill"
            visible: pane.selected?.builtInAction !== "onboarding"
            text: pane.selected?.id ? qsTr("Edit skill") : qsTr("Save a copy")
            onClicked: pane.edit(pane.selected)
        }
        Button {
            visible: Boolean(pane.selected?.id)
            text: qsTr("Delete skill")
            onClicked: removeDialog.open()
        }
    }

    Label {
        visible: Boolean(text)
        Layout.fillWidth: true
        text: pane.notice
        wrapMode: Text.Wrap
    }

    Dialog {
        id: editor
        background: Rectangle { radius: 24; color: pane.shell.surface }
        objectName: "skillEditor"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(490, pane.shell.width - 30)
        modal: true
        title: skillId ? qsTr("Edit skill") : qsTr("New skill")
        property string skillId: ""
        property string notice: ""
        ColumnLayout {
            width: parent.width
            TextField {
                id: titleField
                objectName: "skillTitle"
                Layout.fillWidth: true
                placeholderText: qsTr("Skill name")
                maximumLength: 160
            }
            RowLayout {
                Layout.fillWidth: true
                ComboBox {
                    id: scope
                    objectName: "skillScope"
                    Layout.fillWidth: true
                    model: pane.scopes
                    textRole: "label"
                    valueRole: "name"
                }
                ComboBox {
                    id: mode
                    model: [qsTr("Ask"), qsTr("Research"), qsTr("Delegate across tabs"), qsTr("Operate"), qsTr("Auto")]
                }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 160
                contentWidth: availableWidth
                clip: true
                TextArea {
                    id: instructions
                    objectName: "skillInstructions"
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    placeholderText: qsTr("Write the reusable steps, inputs, and output format.")
                    onTextChanged: if (length > 4000) remove(4000, length)
                }
            }
            Label { visible: Boolean(text); text: editor.notice; Layout.fillWidth: true; wrapMode: Text.Wrap }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: editor.close() }
                Button {
                    objectName: "saveSkill"
                    text: qsTr("Save skill")
                    enabled: Boolean(titleField.text.trim() && instructions.text.trim())
                    onClicked: {
                        const owner = scope.currentValue || ""
                        if (!editor.skillId && workspace.workflows.some(entry => entry.scope === owner
                                && entry.title === titleField.text.trim())) {
                            editor.notice = qsTr("A skill with this name already exists in this scope.")
                            return
                        }
                        if (!workspace.saveWorkflow(titleField.text, instructions.text, pane.modes[mode.currentIndex],
                                owner, editor.skillId)) {
                            editor.notice = qsTr("Could not save the skill.")
                            return
                        }
                        pane.reset()
                        pane.notice = qsTr("Skill saved.")
                        editor.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: removeDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Delete skill")
        standardButtons: Dialog.Yes | Dialog.Cancel
        Label { text: pane.selected?.title || ""; textFormat: Text.PlainText }
        onAccepted: {
            if (workspace.removeWorkflow(pane.selected?.id || ""))
                pane.selected = null
            else
                pane.notice = qsTr("Could not delete the skill.")
        }
    }
}
