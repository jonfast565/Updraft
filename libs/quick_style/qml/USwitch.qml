import QtQuick
import QtQuick.Templates as T

T.Switch {
    id: control
    property string hint         // what it stands at: no explanation
    property string info         // the explanation, behind a button
    property string article
    implicitWidth: 300
    implicitHeight: Math.max(28, lines.implicitHeight)
    focusPolicy: Qt.StrongFocus
    Accessible.name: text
    Accessible.description: hint
    indicator: Rectangle {
        x: control.width - width
        y: 2
        width: 34
        height: 18
        color: control.checked ? (control.enabled ? Theme.accent : Theme.muted) : "transparent"
        border.width: control.checked ? 0 : 1
        border.color: Theme.edge
        Rectangle {
            x: control.checked ? parent.width - width - 3 : 3
            anchors.verticalCenter: parent.verticalCenter
            width: 12
            height: 12
            color: control.checked ? Theme.onAccent : Theme.edge
            Behavior on x {
                NumberAnimation {
                    duration: Theme.quick
                }
            }
        }
        UFocus {
            shown: control.visualFocus
        }
    }
    contentItem: Column {
        id: lines
        rightPadding: 56
        Row {
            width: parent.width - 56
            spacing: 4
            UText {
                width: Math.min(implicitWidth, parent.width - (more.active ? more.width + 4 : 0))
                text: control.text
                font.weight: Font.Medium
                color: control.enabled ? Theme.ink : Theme.muted
            }
            UInfoSlot {
                id: more
                anchors.verticalCenter: parent.verticalCenter
                about: control.text
                words: control.info
                article: control.article
            }
        }
        UText {
            width: parent.width - 56
            visible: control.hint !== ""
            text: control.hint
            font.pixelSize: Theme.small
            color: Theme.muted
        }
    }
}
