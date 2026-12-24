import QtQuick
import QtQuick.Templates as T

// One of several, of which one is on. A square on its corner, so it is not taken for a box to tick.
T.RadioButton {
    id: control
    implicitWidth: 300
    implicitHeight: Math.max(24, words.implicitHeight + 6)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    font.pixelSize: Theme.body
    Accessible.name: text
    indicator: Item {
        x: 0; y: 5
        width: 14; height: 14
        Rectangle {
            anchors.centerIn: parent
            width: 10; height: 10
            rotation: 45
            antialiasing: true
            color: control.enabled && control.hovered ? Theme.hover : "transparent"
            border.width: 1
            border.color: control.checked ? Theme.accent : Theme.edge
            Rectangle { visible: control.checked; anchors.centerIn: parent; width: 6; height: 6; antialiasing: true; color: control.enabled ? Theme.accent : Theme.muted }
        }
        UFocus { shown: control.visualFocus }
    }
    contentItem: Item {
        UText { id: words; x: 22; y: 3; width: parent.width - x; text: control.text; color: control.enabled ? Theme.ink : Theme.muted }
    }
}
