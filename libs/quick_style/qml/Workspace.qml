import QtQuick

// The frame of every window: where (sidebar), which one (list), what about it (detail).
Item {
    id: space
    property alias sidebar: side.data
    property alias list: middle.data
    property alias detail: page.data
    property bool listShown: true
    readonly property bool narrow: width < 860
    Rectangle {
        id: side
        width: space.narrow ? 60 : 204
        height: parent.height
        color: Theme.ground
    }
    Rectangle {
        id: middle
        visible: space.listShown
        anchors.left: side.right
        width: space.listShown ? Math.max(270, Math.min(360, space.width * 0.31)) : 0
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
