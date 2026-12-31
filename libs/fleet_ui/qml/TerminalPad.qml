import QtQuick
import Updraft.Fleet.Sessions

// A terminal and the bar for its history.
FocusScope {
    id: pad
    property alias item: view
    property alias pane: view.pane
    implicitWidth: view.implicitWidth + 12
    implicitHeight: view.implicitHeight
    TerminalItem {
        id: view
        objectName: "terminal"
        focus: true
        anchors {
            left: pad.left
            right: rail.left
            top: pad.top
            bottom: pad.bottom
        }
        ring: "#8db4ff"
        Accessible.role: Accessible.Terminal
        Accessible.name: qsTr("Terminal")
    }
    Rectangle {
        id: rail
        width: 12
        anchors {
            right: pad.right
            top: pad.top
            bottom: pad.bottom
        }
        color: "#171a1f"
        Rectangle {
            id: thumb
            visible: view.lastRow > 0
            x: 3
            width: 6
            height: Math.max(28, rail.height * view.rows / (view.rows + view.lastRow))
            y: view.lastRow > 0 ? (rail.height - height) * view.row / view.lastRow : 0
            color: grip.pressed ? "#a3b2cb" : "#5b6780"
        }
        MouseArea {
            id: grip
            anchors.fill: parent
            enabled: thumb.visible
            Accessible.role: Accessible.ScrollBar
            Accessible.name: qsTr("The terminal's history")
            function to(y: real) {
                view.row = Math.round(Math.max(0, Math.min(1, (y - thumb.height / 2) / (rail.height - thumb.height))) * view.lastRow);
            }
            onPressed: mouse => to(mouse.y)
            onPositionChanged: mouse => to(mouse.y)
        }
    }
}
