pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The products of the fleet. The header has room at its right for adding one.
Item {
    id: side
    required property SoftwareDesk desk
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText { x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Software"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
    }
    UList {
        objectName: "products"
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        name: qsTr("Software")
        model: side.desk.list
        chosen: side.desk.chosen
        onPicked: key => side.desk.chosen = key
        delegate: UListRow { required text; required line; required tone; objectName: "row-" + key; selected: key === (ListView.view as UList)?.chosen }
    }
}
