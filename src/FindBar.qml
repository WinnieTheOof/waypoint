import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtWebEngine

RowLayout {
    id: bar
    required property var page
    property QtObject searchedPage: null
    property int matchCount: -1
    property int currentMatch: 0
    visible: searchedPage !== null

    function open() {
        if (!page)
            return
        const starting = !searchedPage
        searchedPage = page
        field.forceActiveFocus()
        field.selectAll()
        if (starting && field.text.length)
            search(false)
    }

    function dismiss(restoreFocus) {
        const previous = searchedPage
        searchedPage = null
        matchCount = -1
        if (previous) {
            previous.findText("")
            if (restoreFocus && page === previous)
                previous.forceActiveFocus()
        }
    }

    function search(backward) {
        if (searchedPage)
            searchedPage.findText(field.text, backward ? WebEngineView.FindBackward : 0)
    }

    onPageChanged: {
        if (searchedPage && searchedPage !== page)
            dismiss(false)
    }

    Connections {
        target: bar.searchedPage
        function onFindTextFinished(result) {
            if (field.text.length) {
                bar.matchCount = result.numberOfMatches
                bar.currentMatch = result.activeMatch
            }
        }
        function onLoadingChanged(request) {
            if (request.status === WebEngineView.LoadStartedStatus)
                bar.dismiss(false)
        }
    }

    TextField {
        id: field
        objectName: "findField"
        Layout.fillWidth: true
        Layout.minimumWidth: 48
        placeholderText: qsTr("Find on page")
        onTextEdited: {
            bar.matchCount = -1
            bar.search(false)
        }
        onAccepted: bar.search(false)
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Escape) {
                bar.dismiss(true)
                event.accepted = true
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                       && (event.modifiers & Qt.ShiftModifier)) {
                bar.search(true)
                event.accepted = true
            }
        }
    }
    Label {
        objectName: "findMatchCount"
        visible: field.text.length > 0 && bar.matchCount >= 0
        text: bar.matchCount === 0 ? qsTr("No matches") : qsTr("%1 of %2").arg(bar.currentMatch).arg(bar.matchCount)
    }
    ToolButton {
        text: "↑"
        Accessible.name: qsTr("Previous match")
        ToolTip.visible: hovered
        ToolTip.text: Accessible.name
        enabled: field.text.length > 0 && bar.matchCount !== 0
        onClicked: bar.search(true)
    }
    ToolButton {
        text: "↓"
        Accessible.name: qsTr("Next match")
        ToolTip.visible: hovered
        ToolTip.text: Accessible.name
        enabled: field.text.length > 0 && bar.matchCount !== 0
        onClicked: bar.search(false)
    }
    ToolButton {
        text: "×"
        Accessible.name: qsTr("Close find")
        onClicked: bar.dismiss(true)
    }
}
