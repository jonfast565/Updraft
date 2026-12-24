import QtQuick
import QtQuick.Templates as T

// A box to tick with its words beside it, and a line about it under them.
T.CheckBox {
    id: control
    property string hint
    property bool wrong: false
    implicitWidth: 300
    implicitHeight: Math.max(24, words.implicitHeight + 6)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    font.pixelSize: Theme.body
    Accessible.name: text
    Accessible.description: hint
    indicator: Rectangle {
        x: 0; y: 5
        width: 14; height: 14
        color: control.checked ? (control.enabled ? Theme.accent : Theme.muted) : control.enabled && control.hovered ? Theme.hover : "transparent"
        border.width: control.checked ? 0 : 1
        border.color: control.wrong ? Theme.tones[5] : Theme.edge
        UIcon { visible: control.checked; anchors.centerIn: parent; width: 14; height: 14; name: UIcon.Tick; color: Theme.onAccent }
        UFocus { shown: control.visualFocus }
    }
    contentItem: Item {
        Column {
            id: words
            x: 22; y: 3
            width: parent.width - x
            UText { width: parent.width; text: control.text; color: control.enabled ? Theme.ink : Theme.muted }
            UText { width: parent.width; visible: text !== ""; text: control.hint; font.pixelSize: Theme.small; color: Theme.muted }
        }
    }
}
