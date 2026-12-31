import QtQuick
import QtQuick.Templates as T

// A row: what stands for it, its name, a line about it, and one thing at its end.
T.AbstractButton {
    id: row
    required property string key
    property string line
    property string end
    property int tone: 1
    property bool selected: false
    property real progress: -1    // from 0, while something runs
    property bool ring: (ListView.view as UList)?.keyed ?? false
    readonly property string whole: [name.truncated ? text : "", about.truncated ? line : ""].filter(s => s !== "").join("\n")   // of what is cut off
    readonly property bool tells: hovered && whole !== ""
    onTellsChanged: {
        const list = ListView.view as UList;
        if (list && tells) {
            list.told = row;
        } else if (list && list.told === row) {
            list.told = null;
        }
    }
    property alias lead: mark.data
    property alias tail: last.data
    implicitHeight: line === "" ? Theme.slim : Theme.row
    width: ListView.view ? ListView.view.width : implicitWidth
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    onClicked: {
        const list = ListView.view as UList;
        if (!list) {
            return;
        }
        list.forceActiveFocus(Qt.MouseFocusReason);
        list.keyed = false;
        list.picked(key);
    }
    Accessible.role: Accessible.ListItem
    Accessible.name: [text, line, end].filter(s => s !== "").join(", ")
    Accessible.selected: selected
    contentItem: Item {
        Item {
            id: mark
            x: Theme.pad
            width: childrenRect.width
            height: childrenRect.height
            anchors.verticalCenter: parent.verticalCenter
        }
        Column {
            anchors {
                left: mark.right
                leftMargin: mark.width > 0 ? 9 : 0
                right: last.left
                rightMargin: 10
                verticalCenter: parent.verticalCenter
            }
            spacing: 0
            UText {
                id: name
                width: parent.width
                text: row.text
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
            }
            UText {
                id: about
                width: parent.width
                visible: text !== ""
                text: row.line
                font.pixelSize: Theme.small
                color: Theme.tones[row.tone]
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
            }
        }
        Row {
            id: last
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            spacing: 8
            UText {
                visible: text !== ""
                text: row.end
                font.pixelSize: Theme.small
                color: Theme.muted
                wrapMode: Text.NoWrap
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
