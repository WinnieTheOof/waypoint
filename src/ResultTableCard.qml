import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: card
    required property var table
    required property var shell
    property bool persistable: false
    property bool _internalUpdate: false
    signal exportStatus(string message)
    signal tableEdited(var updatedTable)
    signal openUrls(var urls)
    property bool chart: false
    property string chartStyle: "bar"
    property bool editingCells: false
    property var editedTable: null
    property int sortColumn: -1
    property bool sortDescending: false
    readonly property var activeTable: editedTable || table
    readonly property var columns: activeTable?.columns || []
    readonly property var rawRows: activeTable?.rows || []
    readonly property var sortedEntries: {
        const indexed = rawRows.map((row, idx) => ({ row: row, sourceIndex: idx }))
        if (sortColumn < 0 || sortColumn >= columns.length)
            return indexed
        const keys = indexed.map(entry => {
            const text = String(entry.row?.cells?.[sortColumn] ?? "").trim()
            return { text, metric: parseMetric(text) }
        })
        const dir = sortDescending ? -1 : 1
        return indexed.sort((a, b) => {
            const left = keys[a.sourceIndex]
            const right = keys[b.sourceIndex]
            if (!left.text || !right.text)
                return Number(!left.text) - Number(!right.text)
            if (left.metric !== null && right.metric !== null)
                return (left.metric - right.metric) * dir
            if (left.metric !== null || right.metric !== null)
                return (Number(left.metric === null) - Number(right.metric === null)) * dir
            return left.text.localeCompare(right.text) * dir
        })
    }
    readonly property var rows: sortedEntries.map(entry => entry.row)
    readonly property var csvTable: Object.assign({}, activeTable, { rows })
    readonly property bool hasSources: activeTable?.hasSources ?? false
    readonly property var sourceUrls: {
        const urls = []
        const seen = {}
        for (let i = 0; i < rows.length; i++) {
            const raw = String(rows[i]?.url ?? "").trim()
            if (!raw || seen[raw])
                continue
            if (typeof workspace !== "undefined" ? workspace.isWebUrl(raw) : /^https?:\/\/[^/\s]+/i.test(raw)) {
                seen[raw] = true
                urls.push(raw)
            }
        }
        return urls
    }
    readonly property var numericColumns: columns.map((label, index) => ({ label, index }))
        .filter(column => column.index > 0 && rawRows.length > 0 && rawRows.every(row => parseMetric(row.cells[column.index]) !== null))
    readonly property int activeColumn: series.currentValue ?? -1
    readonly property var values: activeColumn < 0 ? [] : rows.map(row => parseMetric(row.cells[activeColumn]) ?? 0)
    readonly property real lowerValue: Math.min(0, ...values)
    readonly property real upperValue: Math.max(0, ...values)
    readonly property real minMetric: values.length ? Math.min(...values) : 0
    readonly property real maxMetric: values.length ? Math.max(...values) : 0
    readonly property real span: upperValue - lowerValue || 1
    readonly property int sourceWidth: 72
    readonly property var columnWidths: {
        const count = columns.length
        if (count === 0)
            return []
        const base = []
        let total = 0
        for (let c = 0; c < count; c++) {
            let maxLen = String(columns[c] ?? "").length
            let allShortMetric = rawRows.length > 0
            for (let r = 0; r < rawRows.length; r++) {
                const text = String(rawRows[r]?.cells?.[c] ?? "").trim()
                if (text.length > maxLen)
                    maxLen = text.length
                if (parseMetric(text) === null && text.length > 12)
                    allShortMetric = false
            }
            let w
            if (c === 0)
                w = Math.max(136, Math.min(200, maxLen * 7.2 + (hasSources ? 44 : 24)))
            else if (allShortMetric)
                w = Math.max(82, Math.min(118, maxLen * 7.5 + 22))
            else
                w = Math.max(120, Math.min(188, maxLen * 7.0 + 24))
            base.push(w)
            total += w
        }
        const avail = Math.max(0, (tableView ? tableView.availableWidth : width) - (hasSources ? sourceWidth : 0))
        if (avail > total && total > 0) {
            const scale = avail / total
            return base.map(w => Math.floor(w * scale))
        }
        return base
    }
    readonly property real cellWidth: columnWidths.length > 0 ? columnWidths[0] : Math.max(102, (width - (hasSources ? sourceWidth : 0)) / Math.max(columns.length, 1))
    visible: rawRows.length > 0
    spacing: 4
    onTableChanged: {
        if (_internalUpdate) {
            editedTable = null
            return
        }
        chart = false
        chartStyle = "bar"
        editingCells = false
        editedTable = null
        sortColumn = -1
        sortDescending = false
    }

    function updateCell(sourceRowIndex, colIndex, newValue) {
        if (!activeTable || !activeTable.rows || sourceRowIndex < 0 || sourceRowIndex >= activeTable.rows.length)
            return
        const row = activeTable.rows[sourceRowIndex]
        if (!row || !row.cells || colIndex < 0 || colIndex >= row.cells.length)
            return
        const normalized = String(newValue ?? "").trim().slice(0, 240)
        if (String(row.cells[colIndex] ?? "") === normalized)
            return
        const copy = JSON.parse(JSON.stringify(activeTable))
        copy.rows[sourceRowIndex].cells[colIndex] = normalized
        editedTable = copy
        _internalUpdate = true
        try {
            tableEdited(copy)
        } finally {
            _internalUpdate = false
        }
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

    function columnWidth(index) {
        return (index >= 0 && index < columnWidths.length) ? columnWidths[index] : cellWidth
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
            objectName: "openTableTabsButton"
            visible: card.sourceUrls.length > 0
            text: card.sourceUrls.length === 1 ? qsTr("Open tab") : qsTr("Open tabs (%1)").arg(card.sourceUrls.length)
            Accessible.name: text
            ToolTip.visible: hovered
            ToolTip.delay: 250
            ToolTip.text: qsTr("Open all comparison sources in new tabs")
            onClicked: card.openUrls(card.sourceUrls)
        }
        ToolButton {
            objectName: "toggleChartStyle"
            visible: card.chart && card.numericColumns.length > 0 && card.values.length > 1
            text: card.chartStyle === "bar" ? qsTr("Line") : qsTr("Bar")
            onClicked: card.chartStyle = card.chartStyle === "bar" ? "line" : "bar"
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
                    objectName: "toggleEditResultCells"
                    text: card.editingCells ? qsTr("Done editing") : qsTr("Edit cells")
                    onTriggered: {
                        card.chart = false
                        card.editingCells = !card.editingCells
                    }
                }
                MenuItem {
                    text: qsTr("Copy CSV")
                    onTriggered: workspace.copy(workspace.tableCsv(card.csvTable))
                }
                MenuItem {
                    objectName: "exportResultCsv"
                    text: qsTr("Export CSV")
                    onTriggered: {
                        const path = workspace.exportTable(card.csvTable)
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

    Label {
        objectName: "resultEditPersistenceNote"
        visible: !card.chart && card.editingCells
        text: card.persistable
            ? qsTr("Editing cells — changes are saved automatically.")
            : qsTr("Editing cells — temporary edits for charts and export only.")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        opacity: 0.72
        font.pixelSize: 12
        Layout.fillWidth: true
    }

    ScrollView {
        id: tableView
        objectName: "resultTableView"
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(280, grid.implicitHeight + (ScrollBar.horizontal.visible ? 14 : 0))
        visible: !card.chart
        contentWidth: grid.implicitWidth
        contentHeight: grid.implicitHeight
        ScrollBar.horizontal.policy: ScrollBar.AsNeeded
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        clip: true

        Column {
            id: grid
            RowLayout {
                id: headerRow
                spacing: 0
                Repeater {
                    model: card.columns
                    delegate: ToolButton {
                        required property int index
                        required property string modelData
                        objectName: "resultColumnHeader-" + index
                        readonly property real colWidth: card.columnWidth(index)
                        Layout.preferredWidth: colWidth
                        Layout.minimumWidth: colWidth
                        Layout.maximumWidth: colWidth
                        Layout.fillHeight: true
                        implicitHeight: Math.max(32, headerLabel.implicitHeight + 10)
                        leftPadding: 8
                        rightPadding: 8
                        topPadding: 4
                        bottomPadding: 4
                        text: modelData + (card.sortColumn === index ? (card.sortDescending ? " ↓" : " ↑") : "")
                        font.weight: Font.DemiBold
                        ToolTip.visible: hovered && Boolean(modelData)
                        ToolTip.delay: 250
                        ToolTip.text: modelData
                        onClicked: card.toggleSort(index)
                        contentItem: Label {
                            id: headerLabel
                            text: parent.text
                            textFormat: Text.PlainText
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            font: parent.font
                            color: parent.palette.buttonText
                        }
                    }
                }
                Label {
                    visible: card.hasSources
                    Layout.preferredWidth: card.sourceWidth
                    Layout.minimumWidth: card.sourceWidth
                    Layout.maximumWidth: card.sourceWidth
                    Layout.fillHeight: true
                    leftPadding: 8
                    rightPadding: 8
                    text: qsTr("Source")
                    textFormat: Text.PlainText
                    verticalAlignment: Text.AlignVCenter
                    font.weight: Font.DemiBold
                }
            }
            Rectangle {
                width: headerRow.implicitWidth
                height: 1
                color: card.shell ? card.shell.edge : "#44888888"
                opacity: 0.7
            }
            Repeater {
                model: card.sortedEntries
                delegate: Column {
                    id: tableRow
                    required property int index
                    required property var modelData
                    readonly property string rowUrl: String(modelData?.row?.url ?? "").trim()
                    readonly property bool hasRowUrl: Boolean(rowUrl) && workspace.isWebUrl(rowUrl)

                    RowLayout {
                        id: tableRowLayout
                        spacing: 0
                        Repeater {
                            model: tableRow.modelData.row.cells
                            delegate: Item {
                                id: cellBox
                                required property int index
                                required property string modelData
                                readonly property real colWidth: card.columnWidth(index)
                                Layout.preferredWidth: colWidth
                                Layout.minimumWidth: colWidth
                                Layout.maximumWidth: colWidth
                                Layout.fillHeight: true
                                implicitHeight: Math.max(36, card.editingCells ? 36 : cellLabel.implicitHeight + 12)

                                HoverHandler {
                                    id: cellHover
                                }
                                ToolTip.visible: cellHover.hovered && !card.editingCells && Boolean(cellBox.modelData)
                                ToolTip.delay: 250
                                ToolTip.text: cellBox.modelData

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 6
                                    spacing: 2
                                    visible: !card.editingCells
                                    Label {
                                        id: cellLabel
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignVCenter
                                        text: cellBox.modelData
                                        textFormat: Text.PlainText
                                        verticalAlignment: Text.AlignVCenter
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 3
                                        elide: Text.ElideRight
                                    }
                                    ToolButton {
                                        visible: cellBox.index === 0 && tableRow.hasRowUrl
                                        Layout.alignment: Qt.AlignVCenter
                                        implicitWidth: 22
                                        implicitHeight: 22
                                        padding: 0
                                        text: "↗"
                                        font.pixelSize: 12
                                        Accessible.name: qsTr("Open row source")
                                        ToolTip.visible: hovered
                                        ToolTip.delay: 250
                                        ToolTip.text: tableRow.rowUrl
                                        onClicked: card.openUrls([tableRow.rowUrl])
                                    }
                                }
                                TextField {
                                    objectName: "resultCellEditor-" + tableRow.index + "-" + cellBox.index
                                    anchors.fill: parent
                                    anchors.margins: 2
                                    visible: card.editingCells
                                    text: cellBox.modelData
                                    onEditingFinished: card.updateCell(tableRow.modelData.sourceIndex, cellBox.index, text)
                                }
                            }
                        }
                        ToolButton {
                            objectName: "resultRowSource"
                            visible: card.hasSources
                            enabled: tableRow.hasRowUrl
                            Layout.preferredWidth: card.sourceWidth
                            Layout.minimumWidth: card.sourceWidth
                            Layout.maximumWidth: card.sourceWidth
                            Layout.alignment: Qt.AlignVCenter
                            implicitHeight: 32
                            text: enabled ? qsTr("Open") : "—"
                            Accessible.name: qsTr("Open row source")
                            ToolTip.visible: hovered && enabled
                            ToolTip.delay: 250
                            ToolTip.text: tableRow.rowUrl
                            onClicked: card.openUrls([tableRow.rowUrl])
                        }
                    }
                    Rectangle {
                        visible: tableRow.index < card.sortedEntries.length - 1
                        width: tableRowLayout.implicitWidth
                        height: 1
                        color: card.shell ? card.shell.edge : "#44888888"
                        opacity: 0.35
                    }
                }
            }
        }
    }

    ScrollView {
        id: chartView
        objectName: "resultChartView"
        visible: card.chart && card.chartStyle === "bar"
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

    Item {
        id: lineChartContainer
        objectName: "resultLineChartView"
        visible: card.chart && card.chartStyle === "line" && card.values.length > 1
        Layout.fillWidth: true
        Layout.preferredHeight: 170
        onVisibleChanged: if (visible) lineCanvas.requestPaint()
        Connections {
            target: card
            function onValuesChanged() { if (lineChartContainer.visible) lineCanvas.requestPaint() }
            function onChartStyleChanged() { if (lineChartContainer.visible) lineCanvas.requestPaint() }
        }
        Canvas {
            id: lineCanvas
            anchors.fill: parent
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                const vals = card.values || []
                if (vals.length < 2 || width < 40 || height < 40)
                    return
                const padL = 16, padR = 16, padT = 18, padB = 26
                const w = width - padL - padR
                const h = height - padT - padB
                const minV = card.minMetric
                const maxV = card.maxMetric
                const spanV = (maxV - minV) || 1
                ctx.strokeStyle = card.shell ? String(card.shell.edge) : "#555555"
                ctx.lineWidth = 1
                ctx.beginPath()
                ctx.moveTo(padL, padT + h)
                ctx.lineTo(padL + w, padT + h)
                ctx.stroke()
                ctx.strokeStyle = typeof theme !== "undefined" ? String(theme.accent) : "#2563eb"
                ctx.lineWidth = 2.5
                ctx.beginPath()
                const pts = []
                for (let i = 0; i < vals.length; i++) {
                    const px = padL + (w * i) / (vals.length - 1)
                    const py = padT + h - ((vals[i] - minV) / spanV) * h
                    pts.push({ x: px, y: py })
                    if (i === 0)
                        ctx.moveTo(px, py)
                    else
                        ctx.lineTo(px, py)
                }
                ctx.stroke()
                ctx.fillStyle = typeof theme !== "undefined" ? String(theme.accent) : "#2563eb"
                for (let i = 0; i < pts.length; i++) {
                    ctx.beginPath()
                    ctx.arc(pts[i].x, pts[i].y, 4, 0, Math.PI * 2)
                    ctx.fill()
                }
            }
        }
    }
}
