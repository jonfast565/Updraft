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
        if (!activeFocus) Qt.callLater(() => { if (list) list.away = !list.activeFocus && list.Window.active; });
    }
    function step(by: int): void {
        keyed = true;
        for (let i = 0; i < count; ++i) {
            if ((itemAtIndex(i) as UListRow)?.key !== chosen) continue;
            const next = Math.max(0, Math.min(count - 1, i + by));
            positionViewAtIndex(next, ListView.Contain);
            forceLayout();
            const row = itemAtIndex(next) as UListRow;
            if (row) picked(row.key);
            return;
        }
        if (count > 0) { positionViewAtIndex(0, ListView.Contain); const first = itemAtIndex(0) as UListRow; if (first) picked(first.key); }
    }
    Keys.onUpPressed: step(-1)
    Keys.onDownPressed: step(1)
}
