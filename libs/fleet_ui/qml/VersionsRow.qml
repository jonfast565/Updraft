pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One product and how many machines have which version, newest first: a bar in shades, and the same in words.
Item {
    id: row
    required property string name
    required property var parts
    implicitHeight: words.height + 14
    Accessible.role: Accessible.StaticText
    Accessible.name: name + ": " + said.text
    Column {
        id: words
        x: Theme.pad
        width: row.width - 2 * x
        spacing: 3
        UText {
            width: parent.width
            text: row.name
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
        }
        Row {
            width: parent.width
            height: 4
            spacing: 1
            Repeater {
                model: row.parts
                Rectangle {
                    required property int index
                    required property var modelData
                    width: Math.max(2, (words.width - row.parts.length + 1) * modelData.share)
                    height: 4
                    color: Theme.accent
                    opacity: Math.max(0.25, 1 - index * 0.3)
                }
            }
        }
        UText {
            id: said
            width: parent.width
            text: row.parts.map(p => qsTr("%1 on %2").arg(p.version).arg(p.machines)).join(", ")
            font.pixelSize: Theme.small
            color: Theme.muted
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 3
        width: parent.width
        height: 1
        color: Theme.line
    }
}
