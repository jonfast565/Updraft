import QtQuick
import QtQuick.Templates as T

T.MenuItem {
    id: item
    property int glyph: UIcon.None
    property string why      // while it is off: the reason, under its name
    implicitWidth: Math.max(180, words.implicitWidth + leftPadding + rightPadding)
    implicitHeight: words.implicitHeight + 8
    leftPadding: glyph === UIcon.None ? 8 : 32
    rightPadding: 12
    font.pixelSize: Theme.body
    Accessible.name: text
    Accessible.description: enabled ? "" : why
    contentItem: Column {
        id: words
        topPadding: 0
        UText {
            text: item.text
            font: item.font
            color: item.enabled ? Theme.ink : Theme.muted
            wrapMode: Text.NoWrap
        }
        UText {
            visible: !item.enabled && item.why !== ""
            text: item.why
            width: 230
            font.pixelSize: Theme.small
            color: Theme.muted
        }
    }
    topPadding: 4
    bottomPadding: 4
    arrow: UIcon {
        visible: item.subMenu !== null
        x: item.width - 20
        y: (item.height - height) / 2
        width: 14
        height: 14
        rotation: -90
        name: UIcon.Down
        color: item.enabled ? Theme.ink : Theme.muted
    }
    background: Rectangle {
        color: item.highlighted && item.enabled ? Theme.selected : "transparent"
        UIcon {
            x: 8
            y: 4
            width: 16
            height: 16
            name: item.glyph
            color: item.enabled ? Theme.ink : Theme.muted
        }
    }
}
