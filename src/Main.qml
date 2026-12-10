import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtWebEngine

ApplicationWindow {
    id: win
    width: 1180
    height: 760
    minimumWidth: 700
    minimumHeight: 480
    visible: true
    title: "Waypoint"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    property bool companionVisible: true
    property bool reading: false
    property int pageRevision: 0
    property int requestRevision: -1
    readonly property var page: browser.item

    function navigate(value) {
        const target = backend.address(value)
        if (target.toString() !== "") {
            browser.active = true
            page.url = target
            page.forceActiveFocus()
        } else {
            addressField.selectAll()
            addressField.forceActiveFocus()
        }
    }

    function ask() {
        const question = prompt.text.trim()
        if (!question || reading || backend.busy || (page && page.loading))
            return
        const destination = page ? page.url : ""
        const revision = pageRevision
        requestRevision = revision
        reading = true
        if (!includePage.checked || !destination.toString()) {
            reading = false
            backend.ask(question, "", "")
            return
        }
        page.runJavaScript("document.body ? document.body.innerText.slice(0, 14000) : ''", 1,
            function (snapshot) {
                reading = false
                if (pageRevision === revision && typeof snapshot === "string")
                    backend.ask(question, destination, snapshot)
            })
    }

    Shortcut { sequence: "Ctrl+L"; onActivated: { addressField.forceActiveFocus(); addressField.selectAll() } }
    Shortcut { sequence: "Ctrl+J"; onActivated: win.companionVisible = !win.companionVisible }
    Shortcut { sequence: "Ctrl+R"; enabled: win.page !== null; onActivated: win.page.reload() }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 10

                ToolButton { text: "‹"; Accessible.name: qsTr("Back"); enabled: win.page ? win.page.canGoBack : false; onClicked: win.page.goBack() }
                ToolButton { text: "›"; Accessible.name: qsTr("Forward"); enabled: win.page ? win.page.canGoForward : false; onClicked: win.page.goForward() }
                ToolButton { text: "↻"; Accessible.name: qsTr("Reload"); enabled: win.page !== null; onClicked: win.page.reload() }
                TextField {
                    id: addressField
                    objectName: "addressField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Enter a web address")
                    onAccepted: win.navigate(text)
                }
                ToolButton {
                    text: qsTr("Companion")
                    checkable: true
                    checked: win.companionVisible
                    onToggled: win.companionVisible = checked
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Loader {
                    id: browser
                    anchors.fill: parent
                    active: false
                    sourceComponent: WebEngineView {
                        objectName: "page"
                        backgroundColor: theme.background
                        profile: WebEngineProfile { offTheRecord: true }
                        settings.localContentCanAccessFileUrls: false
                        settings.javascriptCanOpenWindows: false
                        onLoadingChanged: function (request) {
                            if (request.status === WebEngineView.LoadStartedStatus) {
                                win.pageRevision++
                                backend.clearProposal()
                            }
                            if (request.status === WebEngineView.LoadFailedStatus)
                                loadError.text = request.errorString
                            else
                                loadError.text = ""
                        }
                        onUrlChanged: addressField.text = url.toString()
                        onNavigationRequested: function (request) {
                            if (request.isMainFrame && backend.address(request.url.toString()).toString() === "")
                                request.reject()
                        }
                    }
                }
                ColumnLayout {
                    anchors.centerIn: parent
                    visible: !browser.active
                    spacing: 8
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: "Waypoint"
                        color: theme.foreground
                        font.pixelSize: 44
                        font.weight: Font.DemiBold
                    }
                    Label {
                        text: qsTr("Open a page to read it with your companion.")
                        color: theme.foreground
                        opacity: 0.75
                    }
                }
            }
            Label {
                id: loadError
                visible: text !== ""
                Layout.fillWidth: true
                Layout.margins: 8
                textFormat: Text.PlainText
                elide: Text.ElideRight
            }
        }

        Rectangle {
            visible: win.companionVisible
            Layout.fillHeight: true
            Layout.preferredWidth: Math.min(380, win.width * 0.43)
            color: theme.colors.lighter_background || theme.background
            border.color: Qt.alpha(theme.foreground, 0.16)

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 10

                Label {
                    text: qsTr("Companion")
                    color: theme.foreground
                    font.pixelSize: 24
                    font.weight: Font.DemiBold
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    TextArea {
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        color: theme.foreground
                        text: backend.busy ? qsTr("Waiting for Codex…")
                            : backend.answer || qsTr("Ask a question, summarize the page, or ask where to go next.")
                        background: null
                    }
                }

                Label {
                    visible: backend.proposal.toString() !== "" && !backend.busy && win.requestRevision === win.pageRevision
                    Layout.fillWidth: true
                    text: backend.proposal.toString()
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }

                Button {
                    visible: backend.proposal.toString() !== "" && !backend.busy && win.requestRevision === win.pageRevision
                    text: qsTr("Open suggested page")
                    onClicked: win.navigate(backend.proposal.toString())
                }

                TextField {
                    id: prompt
                    objectName: "prompt"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Ask the companion")
                    maximumLength: 4000
                    onAccepted: win.ask()
                }

                CheckBox {
                    id: includePage
                    text: qsTr("Send page text to Codex")
                }

                Button {
                    text: backend.busy ? qsTr("Stop") : qsTr("Ask Codex")
                    enabled: backend.busy || (!win.reading && (!win.page || !win.page.loading) && prompt.text.trim() !== "")
                    onClicked: backend.busy ? backend.stop() : win.ask()
                }
            }
        }
    }
}
