pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

Item {
    id: row
    enum How {
        Only,
        Toggle,
        Extend
    }
    required property string key
    required property string name
    required property string status
    required property int statusTone
    required property string groups
    required property string tags
    required property string software
    required property string lastSeen
    required property string seenAt
    required property string compliance
    required property int complianceTone
    required property bool chosen
    property var columns: []
    property bool ring: false
    property string tip            // about the cell under the pointer: all of what is cut off, or the exact time
    property real tipAt: 0
    property int tipColumn: -1
    function tell(column: int, about: string, at: real): void {
        if (about === "" && column !== tipColumn) {
            return;   // another cell speaks by now
        }
        tipColumn = column;
        tipAt = at;
        tip = about;
    }
    signal picked(int how)
    signal menuAsked(real x, real y)
    implicitHeight: Theme.slim
    Accessible.role: Accessible.ListItem
    Accessible.name: [name, status, compliance, lastSeen].filter(s => s !== "").join(", ")
    Accessible.selected: chosen
    Accessible.onPressAction: picked(MachineRow.Only)
    function said(column: int): string {
        switch (column) {
        case MachinesDesk.Name:
            return name;
        case MachinesDesk.Status:
            return status;
        case MachinesDesk.Groups:
            return groups;
        case MachinesDesk.Tags:
            return tags;
        case MachinesDesk.Software:
            return software;
        case MachinesDesk.LastSeen:
            return lastSeen;
        default:
            return compliance;
        }
    }
    function toneOf(column: int): int {
        return column === MachinesDesk.Status ? statusTone : column === MachinesDesk.Compliance ? complianceTone : 0;
    }

    Rectangle {
        anchors.fill: parent
        color: row.chosen ? Theme.selected : over.hovered ? Theme.hover : "transparent"
        border.width: row.ring ? 2 : 0
        border.color: Theme.accent
    }
    Rectangle {
        visible: row.chosen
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
    HoverHandler {
        id: over
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: event => {
            if (event.button === Qt.RightButton) {
                row.menuAsked(event.x, event.y);
            } else {
                row.picked(event.modifiers & Qt.ShiftModifier ? MachineRow.Extend : event.modifiers & Qt.ControlModifier ? MachineRow.Toggle : MachineRow.Only);
            }
        }
    }
    UTick {
        objectName: "tick-" + row.key
        x: 9
        anchors.verticalCenter: parent.verticalCenter
        text: qsTr("Choose %1").arg(row.name)
        on: row.chosen
        onClicked: row.picked(MachineRow.Toggle)
    }
    Row {
        x: 34
        height: parent.height
        Repeater {
            model: row.columns
            Item {
                id: cell
                required property var modelData
                readonly property int tone: row.toneOf(modelData.column)
                readonly property bool marked: tone > 0 && words.text !== ""
                readonly property bool under: over.hovered && over.point.position.x - 34 >= x && over.point.position.x - 34 < x + width
                readonly property string about: !under ? "" : modelData.column === MachinesDesk.LastSeen ? row.seenAt : words.truncated ? words.text : ""
                onAboutChanged: row.tell(modelData.column, about, 34 + x)
                width: modelData.width
                height: row.height
                Rectangle {
                    visible: cell.marked
                    width: 7
                    height: 7
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.tones[cell.tone]
                }
                UText {
                    id: words
                    x: cell.marked ? 12 : 0
                    width: parent.width - x - 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.said(cell.modelData.column)
                    font.weight: cell.modelData.column === MachinesDesk.Name ? Font.DemiBold : Font.Normal
                    color: cell.modelData.column === MachinesDesk.Name ? Theme.ink : cell.tone > 3 ? Theme.tones[cell.tone] : Theme.muted
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
            }
        }
    }
}
