import QtQuick

// A thin line that moves while something is being waited for; the words beside it say what.
Item {
    id: line
    property bool on: false
    property string name: qsTr("Waiting")
    implicitHeight: 2
    clip: true
    Accessible.role: Accessible.ProgressBar
    Accessible.name: name
    Accessible.ignored: !on
    Rectangle {
        id: part
        visible: line.on
        width: line.width / 4
        height: parent.height
        color: Theme.accent
        NumberAnimation on x { running: line.on && line.visible; loops: Animation.Infinite; from: -part.width; to: line.width; duration: 1100 }
    }
}
