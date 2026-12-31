pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// One package in list view.
T.AbstractButton {
    id: row
    required property string key
    required property string name
    required property string line
    required property int tone
    required property string version
    required property string category
    required property string publisher
    required property var picture
    required property int hue
    required property int glyph
    required property real progress
    required property bool quiet
    required property int badge
    property var columns: []
    property bool selected: false
    readonly property var cells: [name, version, category, publisher, line]   // by SoftwareShelf.Column
    property bool ring: (GridView.view as UGrid)?.keyed && GridView.view.activeFocus
    width: GridView.view ? GridView.view.cellWidth : implicitWidth
    height: GridView.view ? GridView.view.cellHeight : Theme.slim
    text: name
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    onClicked: (GridView.view as UGrid)?.clicked(key)
    Accessible.role: Accessible.ListItem
    Accessible.name: cells.filter(s => s !== "").join(", ")
    Accessible.selected: selected
    contentItem: Item {
        UMark {
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            picture: row.picture
            name: row.name
            hue: row.hue
            glyph: row.glyph
        }
        Row {
            x: Theme.pad + 26
            height: parent.height
            Repeater {
                model: row.columns
                UText {
                    required property var modelData
                    required property int index
                    width: modelData.width
                    height: row.height
                    rightPadding: 8
                    verticalAlignment: Text.AlignVCenter
                    text: modelData.column === SoftwareShelf.Status && row.quiet && row.badge === UIcon.None ? "" : row.cells[modelData.column]
                    font.weight: modelData.column === SoftwareShelf.Name ? Font.DemiBold : Font.Normal
                    color: modelData.column === SoftwareShelf.Name ? Theme.ink : modelData.column === SoftwareShelf.Status ? Theme.tones[row.tone] : Theme.muted
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
            }
        }
    }
    background: Item {
        Rectangle {
            anchors.fill: parent
            color: row.selected ? Theme.selected : row.hovered ? Theme.hover : "transparent"
            border.width: row.selected && row.ring ? 2 : 0
            border.color: Theme.accent
        }
        Rectangle {
            visible: row.selected
            width: 2
            height: parent.height
            color: Theme.accent
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
        Rectangle {
            visible: row.progress >= 0
            anchors.bottom: parent.bottom
            width: parent.width * Math.min(1, row.progress)
            height: 2
            color: Theme.accent
        }
    }
}
