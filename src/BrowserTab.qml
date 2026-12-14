import QtQuick
import QtWebEngine

WebEngineView {
    id: view
    objectName: "browserPage"
    property string scopeUrl: ""
    property int revision: 0
    property string failure: ""
    signal visited(url address, string heading)
    signal newTabRequested(var request)
    signal sitePermissionRequested(var permission)
    signal documentChanged()
    backgroundColor: theme.background
    settings.localContentCanAccessFileUrls: false
    settings.localContentCanAccessRemoteUrls: false
    settings.javascriptCanOpenWindows: true
    settings.fullScreenSupportEnabled: true

    onUrlChanged: {
        revision++
        documentChanged()
    }
    onLoadingChanged: function (request) {
        if (request.status === WebEngineView.LoadStartedStatus) {
            revision++
            failure = ""
            documentChanged()
        } else if (request.status === WebEngineView.LoadSucceededStatus) {
            visited(url, title)
        } else if (request.status === WebEngineView.LoadFailedStatus) {
            failure = request.errorString
        }
    }
    onRenderProcessTerminated: {
        revision++
        failure = qsTr("This page stopped responding. Reload to try again.")
        documentChanged()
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
}
