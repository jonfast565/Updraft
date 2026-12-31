pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// Rows with a box each (key, text, ticked, and a line if there is one). The arrow keys move, Space ticks.
ListView {
    id: list
    property string name
    signal toggled(string key)
    clip: true
    activeFocusOnTab: true
    boundsBehavior: Flickable.StopAtBounds
    keyNavigationEnabled: true
    highlightFollowsCurrentItem: true
    Accessible.role: Accessible.List
    Accessible.name: name
    T.ScrollBar.vertical: UScroll {}
    Keys.onSpacePressed: {
        if (currentItem) {
            toggled((currentItem as Choice).key);
        }
    }
    component Choice: UCheck {
        required property string key
        required property int index
    }
    delegate: Choice {
        id: row
        required text
        required property bool ticked
        on: ticked
        objectName: "pick-" + key
        width: list.width
        focusPolicy: Qt.NoFocus
        onClicked: {
            list.currentIndex = index;
            list.toggled(key);
        }
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.width: list.activeFocus && row.ListView.isCurrentItem ? 1 : 0
            border.color: Theme.accent
        }
    }
}
