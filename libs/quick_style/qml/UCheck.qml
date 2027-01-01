import QtQuick
import QtQuick.Templates as T

// A box to tick with its words beside it, and a line about it under them. `on` is the model's; a click only says `clicked`.
T.AbstractButton {
    id: check
    property bool on: false
    property bool wrong: false
    property string hint         // what it stands at, or why it is off: no explanation
    property string info         // the explanation, behind a button
    property string article
    implicitWidth: Math.min(Math.max(named.implicitWidth + (more.active ? more.width + 4 : 0), below.visible ? below.implicitWidth : 0), 600) + 24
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
            y: said.y + (named.height - height) / 2
            text: check.text
            on: check.on
            wrong: check.wrong
            Accessible.ignored: true
            onClicked: check.clicked()
        }
        UInfoSlot {
            id: more
            x: said.x + named.width + 4
            y: said.y + (named.height - height) / 2
            about: check.text
            words: check.info
            article: check.article
        }
        Column {
            id: said
            x: 24
            width: parent.width - x
            anchors.verticalCenter: parent.verticalCenter
            UText {
                id: named
                width: Math.min(implicitWidth, parent.width - (more.active ? more.width + 4 : 0))
                text: check.text
                color: check.enabled ? Theme.ink : Theme.muted
                Accessible.ignored: true
            }
            UText {
                id: below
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
