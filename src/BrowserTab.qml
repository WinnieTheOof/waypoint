import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtWebEngine

WebEngineView {
    id: view
    objectName: "browserPage"
    property string scopeUrl: ""
    property int revision: 0
    property string failure: ""
    property bool crashed: false
    property string crashStatus: ""
    property string desiredLifecycle: "active"
    property bool muted: false
    property bool capturingMic: false
    property bool capturingCamera: false
    property bool capturingScreen: false
    readonly property bool audible: view.recentlyAudible
    readonly property bool capturingMedia: capturingMic || capturingCamera || capturingScreen

    signal visited(url address, string heading)
    signal newTabRequested(var request)
    signal sitePermissionRequested(var permission)
    signal documentChanged()
    signal renderCrashed(string reason)
    signal jsDialogRequested(var request)

    audioMuted: muted
    backgroundColor: typeof theme !== "undefined" ? theme.background : "#1e1e1e"

    function markCaptureGranted(permissionType) {
        if (permissionType === WebEnginePermission.MediaAudioCapture)
            capturingMic = true
        else if (permissionType === WebEnginePermission.MediaVideoCapture)
            capturingCamera = true
        else if (permissionType === WebEnginePermission.MediaAudioVideoCapture) {
            capturingMic = true
            capturingCamera = true
        } else if (permissionType === WebEnginePermission.DesktopVideoCapture
                || permissionType === WebEnginePermission.DesktopAudioVideoCapture) {
            capturingScreen = true
        }
    }

    function stopMediaCapture() {
        capturingMic = false
        capturingCamera = false
        capturingScreen = false
        view.reload()
    }
    lifecycleState: desiredLifecycle === "frozen"
        ? WebEngineView.LifecycleState.Frozen
        : desiredLifecycle === "discarded"
            ? WebEngineView.LifecycleState.Discarded
            : WebEngineView.LifecycleState.Active
    settings.localContentCanAccessFileUrls: false
    settings.localContentCanAccessRemoteUrls: false
    settings.javascriptCanOpenWindows: true
    settings.fullScreenSupportEnabled: true

    onUrlChanged: {
        revision++
        capturingMic = false
        capturingCamera = false
        capturingScreen = false
        documentChanged()
    }
    onLoadingChanged: function (request) {
        if (request.status === WebEngineView.LoadStartedStatus) {
            revision++
            failure = ""
            crashed = false
            crashStatus = ""
            documentChanged()
        } else if (request.status === WebEngineView.LoadSucceededStatus) {
            crashed = false
            crashStatus = ""
            visited(url, title)
        } else if (request.status === WebEngineView.LoadFailedStatus) {
            failure = request.errorString
        }
    }
    onRenderProcessTerminated: function (terminationStatus) {
        handleRendererExit(terminationStatus)
    }
    function handleRendererExit(terminationStatus) {
        revision++
        capturingMic = false
        capturingCamera = false
        capturingScreen = false
        if (terminationStatus === WebEngineView.NormalTerminationStatus) {
            documentChanged()
            return
        }
        crashed = true
        if (terminationStatus === WebEngineView.KilledTerminationStatus)
            crashStatus = qsTr("This tab was closed by the system to free memory.")
        else if (terminationStatus === WebEngineView.CrashedTerminationStatus)
            crashStatus = qsTr("This tab crashed unexpectedly.")
        else if (terminationStatus === WebEngineView.AbnormalTerminationStatus)
            crashStatus = qsTr("This tab exited unexpectedly.")
        else
            crashStatus = qsTr("This page stopped responding. Reload to try again.")
        failure = qsTr("This page stopped responding. Reload to try again.")
        renderCrashed(crashStatus)
        documentChanged()
    }
    onJavaScriptDialogRequested: function (request) {
        jsDialogRequested(request)
    }
    onNavigationRequested: function (request) {
        if (request.isMainFrame && request.url.toString() !== "about:blank" &&
            (!workspace.isWebUrl(request.url) || (scopeUrl && !workspace.sameOrigin(scopeUrl, request.url)))) {
            if (scopeUrl)
                failure = qsTr("This worker stayed on its approved site.")
            request.reject()
        }
    }
    onNewWindowRequested: function (request) {
        if (!scopeUrl && request.userInitiated)
            newTabRequested(request)
    }
    onPermissionRequested: function (permission) {
        if (scopeUrl)
            permission.deny()
        else
            sitePermissionRequested(permission)
    }
    onFullScreenRequested: function (request) {
        if (scopeUrl) {
            request.reject()
            return
        }
        request.accept()
        if (request.toggleOn)
            Window.window.showFullScreen()
        else
            Window.window.showNormal()
    }

    Rectangle {
        id: crashOverlay
        objectName: "tabCrashOverlay"
        anchors.fill: parent
        z: 10
        visible: view.crashed
        color: typeof theme !== "undefined" ? theme.background : "#1e1e1e"

        MouseArea {
            anchors.fill: parent
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 32)
            implicitHeight: crashContent.implicitHeight + 36
            radius: typeof theme !== "undefined" ? Math.max(6, theme.radius) : 8
            color: typeof theme !== "undefined"
                ? (theme.colors.lighter_background || Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.05)))
                : "#262626"
            border.color: typeof theme !== "undefined" ? Qt.alpha(theme.foreground, 0.16) : "#444444"
            border.width: 1

            ColumnLayout {
                id: crashContent
                anchors.fill: parent
                anchors.margins: 18
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Tab stopped responding")
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    text: view.crashStatus || qsTr("This page stopped responding. Reload to try again.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: typeof theme !== "undefined"
                        ? Qt.alpha(theme.foreground, 0.78)
                        : Qt.rgba(0.85, 0.85, 0.85, 0.85)
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    Button {
                        objectName: "reloadCrashedTab"
                        text: qsTr("Reload tab")
                        highlighted: true
                        onClicked: {
                            view.crashed = false
                            view.crashStatus = ""
                            view.failure = ""
                            view.reload()
                        }
                    }
                    Item { Layout.fillWidth: true }
                }
            }
        }
    }
}
