import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: card
    required property var table
    required property var shell
    signal exportStatus(string message)
    property bool chart: false
    property int sortColumn: -1
    property bool sortDescending: false
    readonly property var columns: table?.columns || []
    readonly property var rawRows: table?.rows || []
    readonly property var rows: {
        if (sortColumn < 0 || sortColumn >= columns.length)
            return rawRows
        const col = sortColumn
        const dir = sortDescending ? -1 : 1
        return rawRows.slice().sort((a, b) => {
            const av = String(a?.cells?.[col] ?? "").trim()
            const bv = String(b?.cells?.[col] ?? "").trim()
            const an = parseMetric(av)
            const bn = parseMetric(bv)
            if (an !== null && bn !== null)
                return (an - bn) * dir
            return av.localeCompare(bv) * dir
        })
    }
    readonly property bool hasSources: table?.hasSources ?? false
    readonly property var numericColumns: columns.map((label, index) => ({ label, index }))
        .filter(column => column.index > 0 && rawRows.length > 0 && rawRows.every(row => parseMetric(row.cells[column.index]) !== null))
    readonly property int activeColumn: series.currentValue ?? -1
    readonly property var values: activeColumn < 0 ? [] : rows.map(row => parseMetric(row.cells[activeColumn]) ?? 0)
    readonly property real lowerValue: Math.min(0, ...values)
    readonly property real upperValue: Math.max(0, ...values)
    readonly property real minMetric: values.length ? Math.min(...values) : 0
    readonly property real maxMetric: values.length ? Math.max(...values) : 0
    readonly property real span: upperValue - lowerValue || 1
    readonly property int sourceWidth: 88
    readonly property real cellWidth: Math.max(102, (width - (hasSources ? sourceWidth : 0)) / Math.max(columns.length, 1))
    visible: rawRows.length > 0
    spacing: 4
    onTableChanged: {
        chart = false
        sortColumn = -1
        sortDescending = false
    }

    function parseMetric(cell) {
        const text = String(cell ?? "").trim()
        if (!text)
            return null
        if (/^[+-]?(?:\d+(?:\.\d+)?|\.\d+)$/.test(text)) {
            const plain = Number(text)
            return isFinite(plain) ? plain : null
        }
        const match = text.match(/^(?:[$€£¥]\s*)?([+-]?\d{1,3}(?:,\d{3})*(?:\.\d+)?|[+-]?\d+(?:\.\d+)?)(?:\s*(?:EUR|USD|GBP|CHF|SEK|DKK|NOK|GB|TB|MB|MHz|GHz|Wh|W|mm|cm|in|kg|g|Hz|%|ms|s))?$/i)
        if (!match)
            return null
        const parsed = Number(match[1].replace(/,/g, ""))
        return isFinite(parsed) ? parsed : null
    }

    function toggleSort(columnIndex) {
        if (sortColumn === columnIndex) {
            if (!sortDescending) {
                sortDescending = true
            } else {
                sortColumn = -1
                sortDescending = false
            }
        } else {
            sortColumn = columnIndex
            sortDescending = false
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: card.table?.title || qsTr("Comparison table")
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.weight: Font.DemiBold
        }
        ToolButton {
            objectName: "toggleResultChart"
            visible: card.numericColumns.length > 0
            text: card.chart ? qsTr("Table") : qsTr("Chart")
            onClicked: card.chart = !card.chart
        }
        ToolButton {
            objectName: "resultActions"
            text: "⋯"
            Accessible.name: qsTr("Table actions")
            onClicked: tableMenu.open()
            Menu {
                id: tableMenu
                MenuItem {
                    text: qsTr("Copy CSV")
                    onTriggered: workspace.copy(workspace.tableCsv(card.table))
                }
                MenuItem {
                    objectName: "exportResultCsv"
                    text: qsTr("Export CSV")
                    onTriggered: {
                        const path = workspace.exportTable(card.table)
                        card.exportStatus(path ? qsTr("Exported to %1").arg(path) : qsTr("Could not export the table."))
                    }
                }
            }
        }
    }

    ComboBox {
        id: series
        Layout.fillWidth: true
        visible: card.chart && card.numericColumns.length > 1
        model: card.numericColumns
        textRole: "label"
        valueRole: "index"
    }

    Label {
        visible: card.chart && card.numericColumns.length === 1
        text: series.currentText
        textFormat: Text.PlainText
        elide: Text.ElideRight
        Layout.fillWidth: true
    }

    Label {
        visible: card.chart && card.values.length > 0
        text: qsTr("Range: %1 – %2 (%3 items)").arg(card.minMetric).arg(card.maxMetric).arg(card.values.length)
        textFormat: Text.PlainText
        opacity: 0.72
        font.pixelSize: 12
        Layout.fillWidth: true
    }

    ScrollView {
        id: tableView
        objectName: "resultTableView"
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(180, grid.implicitHeight)
        visible: !card.chart
        contentWidth: grid.implicitWidth
        contentHeight: grid.implicitHeight
        clip: true

        Column {
            id: grid
            Row {
                Repeater {
                    model: card.columns
                    delegate: ToolButton {
                        required property int index
                        required property string modelData
                        objectName: "resultColumnHeader-" + index
                        width: card.cellWidth
                        height: 30
                        leftPadding: 8
                        rightPadding: 8
                        text: modelData + (card.sortColumn === index ? (card.sortDescending ? " ↓" : " ↑") : "")
                        font.weight: Font.DemiBold
                        onClicked: card.toggleSort(index)
                        contentItem: Label {
                            text: parent.text
                            textFormat: Text.PlainText
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            font: parent.font
                            color: parent.palette.buttonText
                        }
                    }
                }
                Label {
                    visible: card.hasSources
                    width: card.sourceWidth
                    height: 30
                    text: qsTr("Source")
                    verticalAlignment: Text.AlignVCenter
                    font.weight: Font.DemiBold
                }
            }
            Repeater {
                model: card.rows
                delegate: Row {
                    id: tableRow
                    required property var modelData
                    Repeater {
                        model: tableRow.modelData.cells
                        delegate: Label {
                            required property string modelData
                            width: card.cellWidth
                            height: 34
                            leftPadding: 8
                            rightPadding: 8
                            text: modelData
                            textFormat: Text.PlainText
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                    }
                    ToolButton {
                        objectName: "resultRowSource"
                        visible: card.hasSources
                        enabled: workspace.isWebUrl(tableRow.modelData.url)
                        height: 34
                        width: card.sourceWidth
                        text: enabled ? qsTr("Open") : "—"
                        Accessible.name: qsTr("Open row source")
                        onClicked: card.shell.openCompanionPage(tableRow.modelData.url)
                    }
                }
            }
        }
    }

    ScrollView {
        id: chartView
        objectName: "resultChartView"
        visible: card.chart
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(180, bars.implicitHeight)
        contentWidth: availableWidth
        contentHeight: bars.implicitHeight
        clip: true
        ColumnLayout {
            id: bars
            width: chartView.availableWidth
            spacing: 6
            Repeater {
                model: card.rows
                delegate: RowLayout {
                    required property int index
                    required property var modelData
                    readonly property real metric: card.values[index] ?? 0
                    Layout.fillWidth: true
                    Label {
                        Layout.preferredWidth: Math.min(125, bars.width / 3)
                        text: modelData.cells[0]
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }
                    Item {
                        id: track
                        Layout.fillWidth: true
                        Layout.preferredHeight: 19
                        Rectangle {
                            x: track.width * (0 - card.lowerValue) / card.span
                            width: 1
                            height: track.height
                            color: card.shell.edge
                        }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            x: track.width * (Math.min(metric, 0) - card.lowerValue) / card.span
                            width: track.width * Math.abs(metric) / card.span
                            height: 9
                            radius: 3
                            color: theme.accent
                        }
                    }
                    Label {
                        text: modelData.cells[card.activeColumn] || ""
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 58
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
