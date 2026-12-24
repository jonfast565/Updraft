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
    property bool ring: (ListView.view as UList)?.keyed ?? false
    property alias lead: mark.data
    property alias tail: last.data
    implicitHeight: line === "" ? Theme.slim : Theme.row
    width: ListView.view ? ListView.view.width : implicitWidth
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    onClicked: {
        const list = ListView.view as UList;
        if (!list) return;
        list.forceActiveFocus(Qt.MouseFocusReason);
        list.keyed = false;
        list.picked(key);
    }
    Accessible.role: Accessible.ListItem
    Accessible.name: [text, line, end].filter(s => s !== "").join(", ")
    Accessible.selected: selected
    contentItem: Item {
        Item { id: mark; x: Theme.pad; width: childrenRect.width; height: childrenRect.height; anchors.verticalCenter: parent.verticalCenter }
        Column {
            anchors { left: mark.right; leftMargin: mark.width > 0 ? 9 : 0; right: last.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
            spacing: 0
            UText { width: parent.width; text: row.text; font.weight: Font.DemiBold; elide: Text.ElideRight; wrapMode: Text.NoWrap }
            UText { width: parent.width; visible: text !== ""; text: row.line; font.pixelSize: Theme.small; color: Theme.tones[row.tone]; elide: Text.ElideRight; wrapMode: Text.NoWrap }
        }
        Row {
            id: last
            anchors { right: parent.right; rightMargin: Theme.pad; verticalCenter: parent.verticalCenter }
            spacing: 8
            UText { visible: text !== ""; text: row.end; font.pixelSize: Theme.small; color: Theme.muted; wrapMode: Text.NoWrap }
        }
    }
    background: Item {
        Rectangle {
            anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
            radius: 7
            color: row.selected ? Theme.selected : row.hovered ? Theme.hover : "transparent"
            border.width: row.selected && row.ring ? 2 : 0
            border.color: Theme.accent
        }
    }
}
