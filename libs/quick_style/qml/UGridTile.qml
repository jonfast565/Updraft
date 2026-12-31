import QtQuick
import QtQuick.Templates as T

// A tile of a UGrid: a picture, a name under it, and a word about it, or a mark on the picture that stands for the word.
T.AbstractButton {
    id: tile
    required property string key
    property string line
    property int tone: 1
    property bool quiet: false    // the word is only read out, and the name has its room
    property int badge: UIcon.None
    property bool selected: false
    property real progress: -1    // from 0, while something runs
    property int side: 40
    property bool ring: (GridView.view as UGrid)?.keyed && GridView.view.activeFocus
    property var picture
    property int hue: 0
    property int glyph: UIcon.None
    width: GridView.view ? GridView.view.cellWidth : implicitWidth
    height: GridView.view ? GridView.view.cellHeight : implicitHeight
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    onClicked: (GridView.view as UGrid)?.clicked(key)
    Accessible.role: Accessible.ListItem
    Accessible.name: [text, line].filter(s => s !== "").join(", ")
    Accessible.selected: selected
    contentItem: Item {
        UMark {
            id: mark
            y: 9
            anchors.horizontalCenter: parent.horizontalCenter
            width: tile.side
            height: tile.side
            picture: tile.picture
            name: tile.text
            hue: tile.hue
            glyph: tile.glyph
        }
        Rectangle {
            objectName: "badge"
            visible: tile.badge !== UIcon.None
            anchors {
                right: mark.right
                bottom: mark.bottom
                rightMargin: -5
                bottomMargin: -3
            }
            width: 17
            height: 17
            color: Theme.page
            border.width: 1
            border.color: Theme.tones[tile.tone]
            UIcon {
                anchors.centerIn: parent
                width: 13
                height: 13
                name: tile.badge
                color: Theme.tones[tile.tone]
            }
        }
        UText {
            id: title
            anchors {
                top: mark.bottom
                topMargin: 5
                left: parent.left
                right: parent.right
                leftMargin: 4
                rightMargin: 4
            }
            text: tile.text
            horizontalAlignment: Text.AlignHCenter
            font.weight: Font.DemiBold
            maximumLineCount: tile.quiet ? 2 : 1
            elide: Text.ElideRight
            wrapMode: tile.quiet ? Text.Wrap : Text.NoWrap
        }
        UText {
            anchors {
                top: title.bottom
                left: title.left
                right: title.right
            }
            visible: !tile.quiet
            text: tile.line
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Theme.small
            color: Theme.tones[tile.tone]
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
        }
    }
    background: Item {
        Rectangle {
            anchors {
                fill: parent
                margins: 2
            }
            color: tile.selected ? Theme.selected : tile.hovered ? Theme.hover : "transparent"
            border.width: tile.selected ? (tile.ring ? 2 : 1) : 0
            border.color: Theme.accent
        }
        Rectangle {
            visible: tile.progress >= 0
            x: 2
            y: parent.height - 4
            width: (parent.width - 4) * Math.min(1, tile.progress)
            height: 2
            color: Theme.accent
        }
    }
    UTip {
        shown: tile.hovered && (title.truncated || tile.badge !== UIcon.None)
        text: tile.Accessible.name
    }
}
