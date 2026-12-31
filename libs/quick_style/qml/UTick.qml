import QtQuick
import QtQuick.Templates as T

// A box to tick. `some`: only a part of what it stands for.
T.AbstractButton {
    id: tick
    property bool on: false
    property bool some: false
    property bool wrong: false
    implicitWidth: 16
    implicitHeight: 16
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checked: on
    background: Rectangle {
        anchors.centerIn: parent
        width: 14
        height: 14
        color: tick.on || tick.some ? (tick.enabled ? Theme.accent : Theme.muted) : tick.hovered ? Theme.hover : "transparent"
        border.width: tick.on || tick.some ? 0 : 1
        border.color: tick.wrong ? Theme.tones[5] : Theme.edge
        UIcon {
            visible: tick.on
            anchors.centerIn: parent
            width: 14
            height: 14
            name: UIcon.Tick
            color: Theme.onAccent
        }
        Rectangle {
            visible: tick.some && !tick.on
            anchors.centerIn: parent
            width: 8
            height: 2
            color: Theme.onAccent
        }
    }
}
