import QtQuick
import QtQuick.Templates as T

// The middle of a workspace: rows in groups, one of them selected by its key. The arrow keys move the selection.
ListView {
    id: list
    property string name
    property string chosen
    signal picked(string key)
    property bool keyed: false   // it is used by keyboard, so the row shows where that is
    property bool away: false    // the keyboard went to something else in this window, not to another window
    clip: true
    focus: true
    activeFocusOnTab: true
    boundsBehavior: Flickable.StopAtBounds
    highlightFollowsCurrentItem: false
    bottomMargin: 8
    Accessible.role: Accessible.List
    Accessible.name: name
    T.ScrollBar.vertical: UScroll {}
    onActiveFocusChanged: {
        keyed = activeFocus && away;
        away = false;
        if (!activeFocus) {
            Qt.callLater(() => {
                if (list) {
                    list.away = !list.activeFocus && list.Window.active;
                }
            });
        }
    }
    // The row of the selected one, also when it is scrolled out of view and has no item.
    function at(): int {
        const known = list.model;
        if (known && typeof known.rowOf === "function") {
            return known.rowOf(chosen);
        }
        for (let i = 0; i < count; ++i) {
            if ((itemAtIndex(i) as UListRow)?.key === chosen) {
                return i;
            }
        }
        return -1;
    }
    function go(to: int): void {
        keyed = true;
        if (count === 0) {
            return;
        }
        const next = Math.max(0, Math.min(count - 1, to));
        positionViewAtIndex(next, ListView.Contain);
        forceLayout();
        if (model && typeof model.chooseRow === "function") {
            model.chooseRow(next);   // a model that has only some of its rows here
            return;
        }
        const row = itemAtIndex(next) as UListRow;
        if (row) {
            picked(row.key);
        }
    }
    function step(by: int): void {
        const now = at();
        go(now < 0 ? 0 : now + by);
    }
    readonly property int page: Math.max(1, Math.floor(height / Theme.row) - 1)
    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home) {
            go(0);
        } else if (event.key === Qt.Key_End) {
            go(count - 1);
        } else if (event.key === Qt.Key_PageUp) {
            step(-page);
        } else if (event.key === Qt.Key_PageDown) {
            step(page);
        } else {
            return;
        }
        event.accepted = true;
    }
    property UListRow told: null   // under the pointer, with a text that is cut off
    UTip {
        parent: list.told ?? list
        shown: list.told !== null
        text: list.told?.whole ?? ""
    }
}
