pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Rows of cells under headings; a click on a heading sorts by it.
Item {
    id: table
    property var columns: []          // {text, chars}
    property var rows
    property string name
    property string chosen
    property int sort: -1
    property bool down: false
    property bool sortable: true
    property int toned: -1            // the column that has the row's tone
    signal picked(string key)
    signal sortAsked(int column)
    readonly property real letter: letters.averageCharacterWidth
    readonly property real needed: columns.reduce((sum, c) => sum + widthOf(c), 0)
    readonly property real full: Math.max(width, needed + 2 * Theme.pad)
    function widthOf(column: var): real {
        return column.chars * letter * 1.15 + 20;
    }
    FontMetrics {
        id: letters
        font.pixelSize: Theme.body
    }
    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentWidth: table.full
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        T.ScrollBar.horizontal: UScroll {
            orientation: Qt.Horizontal
            implicitHeight: 10
        }
        Row {
            id: headings
            x: Theme.pad
            height: Theme.slim
            Repeater {
                model: table.columns
                T.AbstractButton {
                    id: heading
                    required property var modelData
                    required property int index
                    readonly property bool sorted: table.sort === index
                    objectName: table.objectName + "Heading" + index
                    width: table.widthOf(modelData)
                    height: Theme.slim
                    text: modelData.text
                    enabled: table.sortable
                    focusPolicy: Qt.TabFocus
                    onClicked: table.sortAsked(index)
                    Accessible.role: Accessible.ColumnHeader
                    Accessible.name: text
                    Accessible.description: sorted ? table.down ? qsTr("Sorted, largest first") : qsTr("Sorted, smallest first") : ""
                    contentItem: UText {
                        text: heading.text + (heading.sorted ? table.down ? " ↓" : " ↑" : "")
                        font.pixelSize: Theme.small
                        font.weight: Font.DemiBold
                        color: heading.sorted ? Theme.ink : Theme.muted
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                    }
                    background: UFocus {
                        shown: heading.visualFocus
                    }
                }
            }
        }
        Rectangle {
            y: headings.height - 1
            width: table.full
            height: 1
            color: Theme.line
        }
        UList {
            id: list
            objectName: table.objectName + "Rows"
            y: headings.height
            width: table.full
            height: flick.height - y
            bottomMargin: table.needed > table.width ? 12 : 0
            name: table.name
            model: table.rows
            chosen: table.chosen
            onPicked: key => table.picked(key)
            delegate: UListRow {
                id: row
                required property var cells
                required tone
                objectName: table.objectName + "-" + key
                text: ""
                selected: key === table.chosen
                Accessible.name: cells.filter(s => s !== "").join(", ")
                lead: Row {
                    Repeater {
                        model: row.cells
                        UText {
                            required property string modelData
                            required property int index
                            width: table.columns[index] ? table.widthOf(table.columns[index]) - 12 : 0
                            rightPadding: 0
                            text: modelData
                            color: index === table.toned ? Theme.tones[row.tone] : Theme.ink
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                        }
                    }
                    spacing: 12
                }
            }
        }
    }
}
