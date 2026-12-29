import QtQuick

// The frame of every window: where (sidebar), which one (list), what about it (detail).
Item {
    id: space
    property alias sidebar: side.data
    property alias list: middle.data
    property alias detail: page.data
    property bool listShown: true
    property bool listFills: false     // it is a table: it takes the room the detail leaves
    property bool detailShown: true
    property int narrowBelow: 760
    readonly property bool narrow: width < narrowBelow
    readonly property real room: width - side.width
    Rectangle {
        id: side
        width: space.narrow ? 44 : 164
        height: parent.height
        color: Theme.ground
        Rectangle { z: 1; anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    Rectangle {
        id: middle
        visible: space.listShown
        anchors.left: side.right
        width: !space.listShown ? 0 : !space.listFills ? Math.max(240, Math.min(320, space.width * 0.28))
             : space.room - (space.detailShown ? Math.max(380, Math.min(520, space.room * 0.42)) : 0)
        height: parent.height
        color: Theme.panel
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    Rectangle {
        id: page
        visible: space.detailShown
        anchors { left: middle.right; right: parent.right }
        height: parent.height
        color: Theme.page
    }
    UWaiting { objectName: "working"; z: 2; width: parent.width; on: Activity.on; name: qsTr("Working") }
}
