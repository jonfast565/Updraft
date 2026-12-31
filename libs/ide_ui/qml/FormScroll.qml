import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Scrolls a form, and to the field that gets the keyboard.
Flickable {
    id: flick
    default property alias parts: body.data
    readonly property Item held: Window.activeFocusItem
    contentHeight: body.height
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    T.ScrollBar.vertical: UScroll {}
    onHeldChanged: {
        let up = held;
        while (up && up !== body) {
            up = up.parent;
        }
        if (!visible || !up || held === body) {
            return;
        }
        const top = held.mapToItem(body, 0, 0).y;
        if (top < contentY + 24) {
            contentY = Math.max(0, top - 24);
        } else if (top + held.height > contentY + height - 24) {
            contentY = Math.min(Math.max(0, contentHeight - height), top + held.height + 24 - height);
        }
    }
    Item {
        id: body
        width: flick.width
        height: childrenRect.y + childrenRect.height
    }
}
