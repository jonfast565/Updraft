import QtQuick
import Updraft.Style

// Over a list: its search, which also says what the list is, and what can be done with all of it.
Item {
    id: head
    property string name
    property alias fieldName: field.objectName
    property string search
    signal sought(string text)
    signal down                 // down, into the list
    default property alias tools: ends.data
    function find(): void {
        field.forceActiveFocus(Qt.ShortcutFocusReason);
        field.selectAll();
    }
    implicitHeight: Theme.header
    UField {
        id: field
        anchors {
            left: parent.left
            leftMargin: 8
            right: ends.left
            rightMargin: ends.width > 0 ? 4 : 2
            verticalCenter: parent.verticalCenter
        }
        placeholderText: head.name
        text: head.search
        Accessible.name: head.name
        onTextEdited: head.sought(text)
        Keys.onDownPressed: head.down()
        Keys.onReturnPressed: head.down()
        Keys.onEscapePressed: head.sought("")
    }
    Row {
        id: ends
        anchors {
            right: parent.right
            rightMargin: 6
            verticalCenter: parent.verticalCenter
        }
    }
}
