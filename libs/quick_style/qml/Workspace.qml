import QtQuick

// The frame of every window: where (sidebar), which one (list), what about it (detail).
Item {
    id: space
    property alias sidebar: side.data
    property alias list: middle.data
    property alias detail: page.data
    property bool listShown: true
    readonly property bool narrow: width < 760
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
        width: space.listShown ? Math.max(240, Math.min(320, space.width * 0.28)) : 0
        height: parent.height
        color: Theme.panel
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    Rectangle {
        id: page
        anchors { left: middle.right; right: parent.right }
        height: parent.height
        color: Theme.page
    }
}
