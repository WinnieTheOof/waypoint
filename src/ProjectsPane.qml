import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: pane
    objectName: "projectsPane"
    property var shell: null
    property bool privateWindow: false
    property string notice: ""
    property string filterText: ""
    readonly property color surfaceColor: shell?.surface ?? "#222222"
    readonly property color edgeColor: shell?.edge ?? "#444444"
    readonly property var projectList: typeof libraryProjects !== "undefined" && libraryProjects
        ? (filterText.trim() ? libraryProjects.searchProjects(filterText) : libraryProjects.projects) : []
    readonly property var activeProject: {
        const list = typeof libraryProjects !== "undefined" && libraryProjects ? libraryProjects.projects : []
        const sel = typeof libraryProjects !== "undefined" && libraryProjects ? libraryProjects.selectedProjectId : ""
        return list.find(entry => entry.id === sel) || (list.length ? list[0] : null)
    }

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        width: pane.availableWidth
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("Projects")
            font.pixelSize: 22
            font.weight: Font.DemiBold
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Group links, chats, and notes for ongoing workflows like laptop shopping or coursework.")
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
                    text: qsTr("New project")
                    font.weight: Font.DemiBold
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    TextField {
                        id: projectNameField
                        objectName: "projectNameField"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Project name (for example, University Courses)")
                    }
                    Button {
                        objectName: "createProjectButton"
                        text: qsTr("Create project")
                        highlighted: true
                        onClicked: {
                            if (typeof libraryProjects === "undefined" || !libraryProjects)
                                return
                            const res = libraryProjects.createProject(projectNameField.text, projectDescField.text, "#2563eb")
                            if (res.ok) {
                                projectNameField.clear()
                                projectDescField.clear()
                                pane.notice = qsTr("Project created.")
                            } else {
                                pane.notice = res.error || qsTr("Could not create project.")
                            }
                        }
                    }
                }
                TextField {
                    id: projectDescField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Optional description or criteria")
                }
            }
        }

        TextField {
            Layout.fillWidth: true
            placeholderText: qsTr("Filter projects…")
            text: pane.filterText
            onTextChanged: pane.filterText = text
        }

        Label {
            Layout.fillWidth: true
            visible: Boolean(pane.notice)
            text: pane.notice
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        Flow {
            Layout.fillWidth: true
            spacing: 6
            visible: pane.projectList.length > 0
            Repeater {
                model: pane.projectList
                delegate: Button {
                    required property var modelData
                    highlighted: pane.activeProject?.id === modelData.id
                    text: modelData.name + " (" + modelData.itemCount + ")"
                    onClicked: if (typeof libraryProjects !== "undefined" && libraryProjects) libraryProjects.selectProject(modelData.id)
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: pane.projectList.length === 0
            text: qsTr("No projects yet. Create one above to collect links, notes, and chats.")
            opacity: 0.75
            wrapMode: Text.Wrap
        }

        Frame {
            Layout.fillWidth: true
            visible: Boolean(pane.activeProject)
            background: Rectangle {
                color: pane.surfaceColor
                border.color: pane.edgeColor
                border.width: 1
                radius: 8
            }
            ColumnLayout {
                width: parent.width
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    Rectangle {
                        width: 10
                        height: 10
                        radius: 5
                        color: pane.activeProject?.color || "#2563eb"
                    }
                    Label {
                        Layout.fillWidth: true
                        text: pane.activeProject?.name || ""
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }
                    Button {
                        text: qsTr("Add current page")
                        enabled: Boolean(pane.shell?.page && workspace.isWebUrl(pane.shell.page.url))
                        onClicked: {
                            if (!pane.activeProject || typeof libraryProjects === "undefined" || !libraryProjects)
                                return
                            const res = libraryProjects.addLink(pane.activeProject.id,
                                pane.shell.page.title || String(pane.shell.page.url), String(pane.shell.page.url))
                            pane.notice = res.ok ? qsTr("Saved current page to project.") : (res.error || "")
                        }
                    }
                    ToolButton {
                        text: qsTr("Delete")
                        onClicked: if (pane.activeProject && typeof libraryProjects !== "undefined" && libraryProjects) libraryProjects.removeProject(pane.activeProject.id)
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: Boolean(pane.activeProject?.description)
                    text: pane.activeProject?.description || ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    opacity: 0.85
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Saved links")
                    font.weight: Font.DemiBold
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    TextField {
                        id: addLinkUrlField
                        Layout.fillWidth: true
                        placeholderText: "https://…"
                    }
                    Button {
                        text: qsTr("Add link")
                        onClicked: {
                            if (!pane.activeProject || typeof libraryProjects === "undefined" || !libraryProjects)
                                return
                            const res = libraryProjects.addLink(pane.activeProject.id, addLinkUrlField.text, addLinkUrlField.text)
                            if (res.ok)
                                addLinkUrlField.clear()
                            pane.notice = res.ok ? qsTr("Link added.") : (res.error || "")
                        }
                    }
                }

                Repeater {
                    model: pane.activeProject?.links || []
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: modelData.title || modelData.url
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        ToolButton {
                            text: qsTr("Open")
                            onClicked: if (pane.shell) pane.shell.openTab(modelData.url, true, null)
                        }
                        ToolButton {
                            text: "×"
                            Accessible.name: qsTr("Remove link")
                            onClicked: if (pane.activeProject && typeof libraryProjects !== "undefined" && libraryProjects) libraryProjects.removeLink(pane.activeProject.id, modelData.url)
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Project notes")
                    font.weight: Font.DemiBold
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    TextField {
                        id: addNoteField
                        Layout.fillWidth: true
                        placeholderText: qsTr("Add a note, budget limit, or reminder…")
                    }
                    Button {
                        text: qsTr("Add note")
                        onClicked: {
                            if (!pane.activeProject || typeof libraryProjects === "undefined" || !libraryProjects)
                                return
                            if (libraryProjects.addNote(pane.activeProject.id, addNoteField.text))
                                addNoteField.clear()
                        }
                    }
                }

                Repeater {
                    model: pane.activeProject?.notes || []
                    delegate: RowLayout {
                        required property int index
                        required property string modelData
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: modelData
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                        ToolButton {
                            text: "×"
                            Accessible.name: qsTr("Remove note")
                            onClicked: if (pane.activeProject && typeof libraryProjects !== "undefined" && libraryProjects) libraryProjects.removeNote(pane.activeProject.id, index)
                        }
                    }
                }
            }
        }
    }
}
