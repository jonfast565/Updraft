import QtQuick
import QtQuick.Templates as T

// A box to tick with what it is about beside it.
T.AbstractButton {
    id: check
    property bool on: false
    implicitWidth: Math.min(words.implicitWidth, 600) + 24
    implicitHeight: Math.max(Theme.slim, words.implicitHeight + 6)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checkable: true
    Accessible.checked: on
    contentItem: Item {
        UTick { x: 2; y: (Math.min(parent.height, Theme.slim) - height) / 2; text: check.text; on: check.on; Accessible.ignored: true; onClicked: check.clicked() }
        UText { id: words; x: 24; width: parent.width - x; anchors.verticalCenter: parent.verticalCenter; text: check.text; color: check.enabled ? Theme.ink : Theme.muted; Accessible.ignored: true }
    }
    background: Rectangle { color: check.enabled && check.hovered ? Theme.hover : "transparent"; UFocus { shown: check.visualFocus } }
}
