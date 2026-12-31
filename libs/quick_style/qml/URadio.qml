import QtQuick
import QtQuick.Templates as T

// One of several, of which one is on: a square that is filled in. A box to tick has a tick.
T.RadioButton {
    id: control
    implicitWidth: 300
    implicitHeight: Math.max(24, words.implicitHeight + 6)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    font.pixelSize: Theme.body
    Accessible.name: text
    indicator: Item {
        x: 0
        y: 5
        width: 14
        height: 14
        Rectangle {
            anchors.centerIn: parent
            width: 14
            height: 14
            color: control.checked ? (control.enabled ? Theme.accent : Theme.muted) : control.enabled && control.hovered ? Theme.hover : "transparent"
            border.width: control.checked ? 0 : 1
            border.color: Theme.edge
        }
        UFocus {
            shown: control.visualFocus
        }
    }
    contentItem: Item {
        UText {
            id: words
            x: 22
            y: 3
            width: parent.width - x
            text: control.text
            color: control.enabled ? Theme.ink : Theme.muted
        }
    }
}
