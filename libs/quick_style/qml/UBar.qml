import QtQuick

// How far something is, from 0 to 1, with the number beside it.
Item {
    id: bar
    property double value: 0
    property string name
    readonly property int percent: Math.round(100 * Math.max(0, Math.min(1, value)))
    implicitHeight: number.implicitHeight
    Accessible.role: Accessible.ProgressBar
    Accessible.name: qsTr("%1: %2%").arg(name).arg(percent)
    Rectangle {
        id: frame
        anchors {
            left: parent.left
            right: number.left
            rightMargin: 8
            verticalCenter: parent.verticalCenter
        }
        height: 8
        color: "transparent"
        border.color: Theme.edge
        Rectangle {
            x: 2
            y: 2
            width: (frame.width - 4) * bar.percent / 100
            height: 4
            color: Theme.accent
            Behavior on width {
                enabled: bar.value > 0
                NumberAnimation {
                    duration: Theme.calm
                }
            }
        }
    }
    UText {
        id: number
        anchors {
            right: parent.right
            verticalCenter: parent.verticalCenter
        }
        width: 36
        horizontalAlignment: Text.AlignRight
        text: bar.percent + "%"
        Accessible.ignored: true
    }
}
