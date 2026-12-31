import QtQuick

// A thin line that moves while something is being waited for; the words beside it say what. It stays for a moment, so that
// something quick is seen, too.
Item {
    id: line
    property bool on: false
    property string name: qsTr("Waiting")
    readonly property bool shown: on || rest.running
    onOnChanged: {
        if (on) {
            rest.restart();
        }
    }
    Component.onCompleted: {
        if (on) {
            rest.restart();
        }
    }
    implicitHeight: 2
    clip: true
    Accessible.role: Accessible.ProgressBar
    Accessible.name: name
    Accessible.ignored: !shown
    Timer {
        id: rest
        interval: 600
    }
    Rectangle {
        id: part
        visible: line.shown
        width: line.width / 4
        height: parent.height
        color: Theme.accent
        NumberAnimation on x {
            running: line.shown && line.visible && Theme.calm > 0
            loops: Animation.Infinite
            from: -part.width
            to: line.width
            duration: 1100
        }
    }
}
