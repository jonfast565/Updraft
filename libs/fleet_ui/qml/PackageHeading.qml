import QtQuick
import Updraft.Style

// Which software a pane is about: its picture, its name, and how it stands.
Item {
    id: heading
    property alias picture: mark.picture
    property alias hue: mark.hue
    property alias glyph: mark.glyph
    property string name
    property string line
    property string standing
    property int tone: 1
    height: Math.max(mark.height, words.height)
    UMark {
        id: mark
        width: 40
        height: 40
        name: heading.name
    }
    Column {
        id: words
        anchors {
            left: mark.right
            leftMargin: 12
            right: parent.right
        }
        y: Math.max(0, (mark.height - height) / 2)
        spacing: 2
        UText {
            objectName: "productName"
            width: parent.width
            text: heading.name
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        UText {
            objectName: "productLine"
            width: parent.width
            visible: text !== ""
            text: heading.line
            color: Theme.muted
        }
        UBadge {
            objectName: "productState"
            visible: heading.standing !== ""
            text: heading.standing
            tone: heading.tone
        }
    }
}
