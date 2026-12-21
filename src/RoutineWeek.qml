import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: week
    objectName: "routineWeek"
    required property var routines
    property date now: new Date()
    property int selectedDay: 0
    readonly property var days: {
        const result = []
        for (let i = 0; i < 7; ++i)
            result.push(daySchedule(i))
        return result
    }

    // Day boundaries follow local time. Repeats use the same fixed elapsed
    // minutes as RoutineScheduler, including on 23- and 25-hour days.
    function daySchedule(index) {
        const date = new Date(now.getFullYear(), now.getMonth(), now.getDate() + index)
        const start = Math.max(date.getTime(), now.getTime())
        const end = new Date(now.getFullYear(), now.getMonth(), now.getDate() + index + 1).getTime()
        const rows = []
        for (const row of routines) {
            if (row.trigger || row.paused || !(row.next > 0) || row.next >= end)
                continue
            const step = row.interval * 60000
            let first = row.next
            if (first < start) {
                if (!(step > 0))
                    continue
                first += Math.ceil((start - first) / step) * step
            }
            if (first >= end)
                continue
            const count = step > 0 ? Math.ceil((end - first) / step) : 1
            rows.push(Object.assign({}, row, { firstOnDay: first, runsOnDay: count }))
        }
        rows.sort((a, b) => a.firstOnDay - b.firstOnDay)
        return { date, rows }
    }

    onVisibleChanged: {
        if (visible) {
            now = new Date()
            selectedDay = 0
        }
    }
    Timer {
        running: week.visible
        repeat: true
        interval: 60000
        onTriggered: week.now = new Date()
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 2
        Repeater {
            model: 7
            ToolButton {
                id: day
                required property int index
                readonly property var schedule: week.days[index]
                readonly property bool selected: week.selectedDay === index
                objectName: "routineDay-" + index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                implicitHeight: 57
                padding: 2
                Accessible.name: schedule.date.toLocaleDateString(Qt.locale(), Locale.LongFormat)
                Accessible.checkable: true
                Accessible.checked: selected
                background: Rectangle {
                    radius: 9
                    color: Qt.alpha(day.palette.text, day.selected ? 0.15 : day.hovered ? 0.09 : 0.035)
                    border.color: day.visualFocus ? day.palette.highlight : "transparent"
                }
                contentItem: ColumnLayout {
                    spacing: 1
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        text: Qt.formatDate(day.schedule.date, "ddd")
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        font.weight: day.selected ? Font.Bold : Font.Normal
                        text: day.schedule.date.getDate()
                    }
                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        implicitWidth: 5
                        implicitHeight: 5
                        radius: 3
                        color: day.schedule.rows.length ? day.palette.text : "transparent"
                    }
                }
                onClicked: week.selectedDay = index
            }
        }
    }
    Label {
        Layout.fillWidth: true
        text: week.days[week.selectedDay].date.toLocaleDateString(Qt.locale(), Locale.LongFormat)
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }
}
