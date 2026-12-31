import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// What a page has in it, one under the other. It scrolls when there is more than fits, and to what gets the keyboard.
Flickable {
    id: view
    property Item first                  // gets the keyboard when the page comes up
    property real spare: height - 2 * Theme.pad
    default property alias parts: column.data
    readonly property Item held: Window.activeFocusItem
    contentHeight: column.height + 2 * Theme.pad
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    T.ScrollBar.vertical: UScroll {}
    onHeldChanged: {
        let above = held;
        while (above && above !== column) {
            above = above.parent;
        }
        if (!above) {
            return;
        }
        const top = held.mapToItem(column, 0, 0).y, bottom = top + held.height + 2 * Theme.pad;
        contentY = Math.max(0, top < contentY ? top : bottom > contentY + height ? Math.min(top, bottom - height) : contentY);
    }
    Column {
        id: column
        x: Theme.pad
        y: Theme.pad
        width: view.width - 2 * Theme.pad
        spacing: 8
    }
}
