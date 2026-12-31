pragma ComponentBehavior: Bound
import QtQuick

// Months side by side with some of their days marked, to look at. A marked day is filled and bold, and has a name that says what it is.
// The arrow keys turn it, like the buttons.
FocusScope {
    id: calendar
    property var months: []       // [{name, offset: empty places before the first day, days: [{day, on, about}]}]
    property var weekdays: []     // seven letters, the week's first day first
    property string name
    property bool earlier: false
    property bool later: false
    signal turned(int by)
    readonly property int cell: 22
    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight
    activeFocusOnTab: false
    Accessible.role: Accessible.Grouping
    Accessible.name: name
    Keys.onLeftPressed: {
        if (earlier) {
            turned(-1);
        }
    }
    Keys.onRightPressed: {
        if (later) {
            turned(1);
        }
    }
    Row {
        id: row
        spacing: 16
        Repeater {
            model: calendar.months.length   // not the months: a button would lose the keyboard when it is turned
            Column {
                id: month
                required property int index
                readonly property var about: calendar.months[index] ?? ({
                        name: "",
                        offset: 0,
                        days: []
                    })
                spacing: 2
                Item {
                    width: 7 * calendar.cell
                    height: Theme.slim
                    UText {
                        anchors.centerIn: parent
                        text: month.about.name
                        font.weight: Font.Medium
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    UButton {
                        objectName: "calendarBack"
                        visible: month.index === 0
                        anchors {
                            left: parent.left
                            verticalCenter: parent.verticalCenter
                        }
                        width: 24
                        height: 24
                        kind: "quiet"
                        text: "‹"
                        Accessible.name: qsTr("Earlier months")
                        enabled: calendar.earlier
                        why: qsTr("There is no run before.")
                        onClicked: calendar.turned(-1)
                    }
                    UButton {
                        objectName: "calendarOn"
                        visible: month.index === calendar.months.length - 1
                        anchors {
                            right: parent.right
                            verticalCenter: parent.verticalCenter
                        }
                        width: 24
                        height: 24
                        kind: "quiet"
                        text: "›"
                        Accessible.name: qsTr("Later months")
                        enabled: calendar.later
                        why: qsTr("There is no run after.")
                        onClicked: calendar.turned(1)
                    }
                }
                Row {
                    Repeater {
                        model: calendar.weekdays
                        UText {
                            required property string modelData
                            width: calendar.cell
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData
                            color: Theme.muted
                            font.pixelSize: Theme.small
                            font.weight: Font.DemiBold
                            Accessible.ignored: true
                        }
                    }
                }
                Grid {
                    columns: 7
                    Repeater {
                        model: 42   // six weeks, so that turning it does not move what is under it
                        Rectangle {
                            id: place
                            required property int index
                            readonly property var day: month.about.days[index - month.about.offset] ?? null
                            readonly property bool on: day?.on ?? false
                            objectName: on ? "calendarDay" : ""
                            width: calendar.cell
                            height: calendar.cell
                            color: on ? Theme.accent : "transparent"
                            border {
                                width: on ? 1 : 0
                                color: Theme.raised
                            }
                            Accessible.role: Accessible.StaticText
                            Accessible.name: day?.about ?? ""
                            Accessible.ignored: !on
                            UText {
                                anchors.centerIn: parent
                                text: place.day?.day ?? ""
                                font.pixelSize: Theme.small
                                font.weight: place.on ? Font.DemiBold : Font.Normal
                                color: place.on ? Theme.onAccent : Theme.muted
                                Accessible.ignored: true
                            }
                        }
                    }
                }
            }
        }
    }
}
