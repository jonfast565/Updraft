import QtQuick
import Updraft.Style

// The box with + or − before a row that opens and closes.
Item {
    id: box
    property bool shown: true
    property bool plus: true
    signal toggled
    width: 15
    height: 20
    Rectangle {
        visible: box.shown
        anchors.centerIn: parent
        width: 11
        height: 11
        color: over.hovered ? Theme.hover : Theme.page
        border.width: 1
        border.color: Theme.edge
        Rectangle {
            anchors.centerIn: parent
            width: 5
            height: 1
            color: Theme.ink
        }
        Rectangle {
            visible: box.plus
            anchors.centerIn: parent
            width: 1
            height: 5
            color: Theme.ink
        }
    }
    HoverHandler {
        id: over
    }
    MouseArea {
        enabled: box.shown
        anchors.fill: parent
        anchors.margins: -3
        onClicked: box.toggled()
    }
}
