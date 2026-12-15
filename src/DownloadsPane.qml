import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtWebEngine

ColumnLayout {
    id: pane
    required property bool privateWindow
    property bool settingsMode: false
    property bool selectingFolder: false
    property bool promptingForFile: false
    property var awaitingLocation: []
    property var active: []
    property var privateHistory: []
    readonly property var history: privateWindow ? privateHistory : workspace.downloadHistory
    signal statusChanged(string message)
    spacing: 8

    function reservedPaths() {
        return active.map(entry => entry.path)
    }

    function request(download) {
        if (download.view?.scopeUrl || active.length + awaitingLocation.length >= 20) {
            download.cancel()
            return
        }
        if (!privateWindow && !workspace.askDownloadLocation) {
            start(download, suggestedFile(download))
        } else {
            awaitingLocation = [...awaitingLocation, download]
            if (awaitingLocation.length === 1)
                promptForLocation()
        }
    }

    function suggestedFile(download) {
        return workspace.suggestedDownloadFile(download.suggestedFileName || download.downloadFileName, reservedPaths())
    }

    function promptForLocation() {
        if (!awaitingLocation.length || selectingFolder || promptingForFile)
            return
        promptingForFile = true
        downloadPicker.chooseSaveFile(suggestedFile(awaitingLocation[0]), workspace.downloadFolder)
    }

    function chooseFolder() {
        if (selectingFolder || promptingForFile)
            return
        selectingFolder = true
        downloadPicker.chooseFolder(workspace.downloadFolder)
    }

    function finishPrompt(file) {
        if (selectingFolder) {
            selectingFolder = false
            if (file && !workspace.setDownloadFolder(file))
                statusChanged(qsTr("Could not use that folder."))
            Qt.callLater(promptForLocation)
            return
        }
        if (!promptingForFile || !awaitingLocation.length)
            return
        promptingForFile = false
        const download = awaitingLocation[0]
        awaitingLocation = awaitingLocation.slice(1)
        if (file)
            start(download, file)
        else
            download.cancel()
        Qt.callLater(promptForLocation)
    }

    function start(download, file) {
        const target = workspace.downloadTarget(file)
        if (!target.path || reservedPaths().includes(target.path)) {
            download.cancel()
            statusChanged(qsTr("Choose an available path to save the download."))
            return
        }
        download.downloadDirectory = target.directory
        download.downloadFileName = target.name
        active = [{ request: download, path: target.path }, ...active]
        statusChanged(qsTr("Downloading %1…").arg(target.name))
        download.accept()
    }

    function cancelPending() {
        selectingFolder = false
        promptingForFile = false
        downloadPicker.cancel()
        const requests = awaitingLocation
        awaitingLocation = []
        for (const download of requests)
            download.cancel()
    }

    function finish(download) {
        const entry = active.find(item => item.request === download)
        if (!entry)
            return
        if (download.state === WebEngineDownloadRequest.DownloadInterrupted && !download.isFinished) {
            statusChanged(qsTr("Download interrupted. %1").arg(download.interruptReasonString))
            return
        }
        const state = download.state === WebEngineDownloadRequest.DownloadCompleted ? "completed"
            : download.state === WebEngineDownloadRequest.DownloadCancelled ? "cancelled" : "failed"
        const record = workspace.recordDownload(download.downloadDirectory, download.downloadFileName, state, !privateWindow)
        if (privateWindow)
            privateHistory = [record, ...privateHistory.slice(0, 99)]
        active = active.filter(item => item !== entry)
        statusChanged(state === "completed" ? qsTr("Downloaded %1").arg(record.name)
            : state === "cancelled" ? qsTr("Cancelled %1").arg(record.name)
            : qsTr("Could not download %1. %2").arg(record.name).arg(download.interruptReasonString))
    }

    function removeEntry(id) {
        if (privateWindow)
            privateHistory = privateHistory.filter(entry => entry.id !== id)
        else
            workspace.forgetDownload(id)
    }

    function stateLabel(state) {
        if (state === "completed")
            return qsTr("Completed")
        if (state === "cancelled")
            return qsTr("Cancelled")
        return qsTr("Failed")
    }

    Connections {
        target: downloadPicker
        function onFilesSelected(urls) { pane.finishPrompt(urls[0] || "") }
        function onSelectionCancelled() { pane.finishPrompt("") }
        function onFailed(message) {
            pane.finishPrompt("")
            pane.statusChanged(message)
        }
    }

    Label {
        Layout.fillWidth: true
        visible: pane.settingsMode
        text: qsTr("Download settings")
        font.pixelSize: 22
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }

    ColumnLayout {
        visible: pane.settingsMode
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 6
        Label { text: qsTr("Download location") }
        Label {
            Layout.fillWidth: true
            text: workspace.downloadDirectory
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            ToolTip.visible: folderHover.hovered
            ToolTip.text: text
            HoverHandler { id: folderHover }
        }
        RowLayout {
            Button {
                objectName: "chooseDownloadFolder"
                text: qsTr("Change folder…")
                enabled: !pane.privateWindow && !pane.selectingFolder && !pane.promptingForFile
                onClicked: pane.chooseFolder()
            }
            Button {
                objectName: "resetDownloadFolder"
                text: qsTr("Reset folder")
                enabled: !pane.privateWindow
                onClicked: workspace.setDownloadFolder()
            }
        }
        CheckBox {
            objectName: "askDownloadLocation"
            text: qsTr("Ask where to save each file")
            checked: pane.privateWindow || workspace.askDownloadLocation
            enabled: !pane.privateWindow
            onToggled: workspace.askDownloadLocation = checked
        }
        Item { Layout.fillHeight: true }
    }

    ScrollView {
        visible: !pane.settingsMode
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            spacing: 8

            Label {
                visible: !pane.active.length && !pane.history.length
                text: qsTr("No downloads yet.")
            }
            Repeater {
                model: pane.active
                delegate: RowLayout {
                    required property var modelData
                    readonly property var download: modelData.request
                    readonly property bool interrupted: download.state === WebEngineDownloadRequest.DownloadInterrupted
                    Layout.fillWidth: true
                    ColumnLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: download.downloadFileName
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                        }
                        ProgressBar {
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Download progress")
                            indeterminate: download.totalBytes <= 0 && !download.isPaused && !interrupted
                            value: download.totalBytes > 0 ? download.receivedBytes / download.totalBytes : 0
                        }
                    }
                    Button {
                        objectName: "pauseActiveDownload"
                        text: download.isPaused || interrupted ? qsTr("Resume") : qsTr("Pause")
                        onClicked: download.isPaused || interrupted ? download.resume() : download.pause()
                    }
                    Button {
                        objectName: "cancelActiveDownload"
                        text: qsTr("Cancel")
                        onClicked: download.cancel()
                    }
                }
            }
            Repeater {
                model: pane.history
                delegate: RowLayout {
                    required property var modelData
                    objectName: "downloadHistoryEntry"
                    Layout.fillWidth: true
                    ColumnLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: modelData.name
                            Accessible.description: modelData.path
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("%1 · %2").arg(pane.stateLabel(modelData.state))
                                .arg(new Date(modelData.date).toLocaleString(Qt.locale(), Locale.ShortFormat))
                            elide: Text.ElideRight
                        }
                    }
                    Button {
                        text: qsTr("Open folder")
                        enabled: modelData.state === "completed"
                        onClicked: Qt.openUrlExternally(modelData.folder)
                    }
                    ToolButton {
                        objectName: "removeDownloadEntry-" + modelData.id
                        text: "×"
                        Accessible.name: qsTr("Remove download from history")
                        onClicked: pane.removeEntry(modelData.id)
                    }
                }
            }
        }
    }
}
