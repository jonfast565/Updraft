import QtQuick
import QtQuick.Templates as T

// A word that can be taken away with a click, such as a filter that is on or a tag.
T.AbstractButton {
    id: chip
    property string hint: qsTr("Remove")
    property int glyph: UIcon.Cancel
    property bool gone: false       // it will be, once saved
    implicitWidth: Math.min(260, row.implicitWidth + 14)
    implicitHeight: 22
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Keys.onReturnPressed: event => {
        if (!event.isAutoRepeat) {
            click();
        }
    }
    Keys.onEnterPressed: event => {
        if (!event.isAutoRepeat) {
            click();
        }
    }
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("%1: %2").arg(hint).arg(text)
    contentItem: Item {
        Row {
            id: row
            x: 7
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            UText {
                width: Math.min(implicitWidth, 226)
                text: chip.text
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
                font.pixelSize: Theme.small
                font.strikeout: chip.gone
                color: chip.gone ? Theme.muted : Theme.ink
            }
            UIcon {
                anchors.verticalCenter: parent.verticalCenter
                width: 12
                height: 12
                name: chip.glyph
                color: Theme.muted
            }
        }
    }
    background: Rectangle {
        color: chip.hovered ? Theme.hover : "transparent"
        border.width: 1
        border.color: Theme.line
        UFocus {
            shown: chip.visualFocus
        }
    }
    UTip {
        shown: chip.hovered
        text: chip.hint
    }
}
