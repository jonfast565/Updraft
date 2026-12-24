pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The products of the fleet, and making a package or a release of a new one.
Item {
    id: side
    required property SoftwareDesk desk
    required property bool adding
    signal addAsked(bool on)
    signal ideAsked
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText { x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Software"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UButton { objectName: "openIde"; kind: "quiet"; anchors { right: add.left; rightMargin: 2; verticalCenter: parent.verticalCenter } text: qsTr("Script IDE"); onClicked: side.ideAsked() }
        UButton { id: add; objectName: "addSoftware"; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } text: qsTr("Add…"); Accessible.name: qsTr("Add software"); enabled: !side.adding; onClicked: side.addAsked(true) }
    }
    UList {
        objectName: "products"
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        name: qsTr("Software")
        model: side.desk.list
        chosen: side.adding ? "" : side.desk.chosen
        onPicked: key => { side.desk.chosen = key; side.addAsked(false); }
        delegate: UListRow { required text; required line; required tone; objectName: "row-" + key; selected: key === (ListView.view as UList)?.chosen }
    }
}
