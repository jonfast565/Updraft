import QtQuick

// The ring around what has the keyboard.
Rectangle {
    property bool shown: parent ? parent.activeFocus : false
    anchors.fill: parent
    anchors.margins: -3
    radius: 10
    color: "transparent"
    border.width: 2
    border.color: Theme.accent
    visible: shown
}
