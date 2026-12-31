import QtQuick
import QtQuick.Templates as T

// A box to tick with its words beside it, and a line about it under them. `on` is the model's; a click only says `clicked`.
T.AbstractButton {
    id: check
    property bool on: false
    property bool wrong: false
    property string hint
    implicitWidth: Math.min(Math.max(words.implicitWidth, about.visible ? about.implicitWidth : 0), 600) + 24
    implicitHeight: Math.max(Theme.slim, said.implicitHeight + 6)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.description: hint
    Accessible.checkable: true
    Accessible.checked: on
    contentItem: Item {
        UTick {
            x: 2
            y: said.y + (words.height - height) / 2
            text: check.text
            on: check.on
            wrong: check.wrong
            Accessible.ignored: true
            onClicked: check.clicked()
        }
        Column {
            id: said
            x: 24
            width: parent.width - x
            anchors.verticalCenter: parent.verticalCenter
            UText {
                id: words
                width: parent.width
                text: check.text
                color: check.enabled ? Theme.ink : Theme.muted
                Accessible.ignored: true
            }
            UText {
                id: about
                visible: text !== ""
                width: parent.width
                text: check.hint
                color: Theme.muted
                font.pixelSize: Theme.small
                Accessible.ignored: true
            }
        }
    }
    background: Rectangle {
        color: check.enabled && check.hovered ? Theme.hover : "transparent"
        UFocus {
            shown: check.visualFocus
        }
    }
}
