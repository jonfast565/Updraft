pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// Tiles side by side, or rows when `columns` is 1. One is chosen by its key. The arrow keys, Home, End and the page keys move it, letters find a
// name, Return and a click open it.
GridView {
    id: grid
    required property KeyedList rows
    property string name
    property string chosen
    property int columns: 0            // 0: as many as fit
    property int least: 104            // the width of a tile
    property bool keyed: false         // it is used by keyboard, so the tile shows where that is
    property string typed
    signal picked(string key)
    signal opened(string key)
    readonly property int across: columns > 0 ? columns : Math.max(1, Math.floor(width / least))
    cellWidth: Math.max(1, Math.floor(width / across))
    model: rows
    clip: true
    activeFocusOnTab: true
    boundsBehavior: Flickable.StopAtBounds
    highlightFollowsCurrentItem: false
    Accessible.role: Accessible.List
    Accessible.name: name
    T.ScrollBar.vertical: UScroll {}
    onActiveFocusChanged: {
        if (activeFocus) {
            keyed = true;   // a click takes it back
        }
    }

    function go(row: int): void {
        if (count === 0) {
            return;
        }
        const at = Math.max(0, Math.min(count - 1, row));
        keyed = true;
        positionViewAtIndex(at, GridView.Contain);
        picked(rows.keyAt(at));
    }
    function show(): void {
        const at = rows.rowOf(chosen);
        if (at >= 0) {
            positionViewAtIndex(at, GridView.Contain);
        }
    }
    // Called by a tile that was clicked.
    function clicked(key: string): void {
        forceActiveFocus(Qt.MouseFocusReason);
        keyed = false;
        picked(key);
        opened(key);
    }
    function find(letters: string): void {
        forget.restart();
        typed += letters;
        const from = rows.rowOf(chosen);
        const at = rows.match(typed, typed.length > 1 ? Math.max(0, from) : from + 1);   // the same letter again: the next one
        if (at >= 0) {
            go(at);
        }
    }
    Timer {
        id: forget
        interval: 900
        onTriggered: grid.typed = ""
    }
    Keys.onPressed: event => {
        const page = Math.max(1, Math.floor(height / cellHeight)) * across;
        const by = ({
                [Qt.Key_Left]: -1,
                [Qt.Key_Right]: 1,
                [Qt.Key_Up]: -across,
                [Qt.Key_Down]: across,
                [Qt.Key_PageUp]: -page,
                [Qt.Key_PageDown]: page,
                [Qt.Key_Home]: -count,
                [Qt.Key_End]: count
            })[event.key];
        const plain = (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) === 0;
        const at = rows.rowOf(chosen);
        if (by !== undefined && plain) {
            go(at < 0 ? 0 : (by === -across || by === across) && (at + by < 0 || at + by >= count) ? at : at + by);
        } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || (event.key === Qt.Key_Space && typed === "")) && chosen !== "" && !event.isAutoRepeat) {
            opened(chosen);
        } else if (plain && event.text.length === 1 && event.text >= " " && event.text !== "\x7f") {
            find(event.text);
        } else {
            return;
        }
        event.accepted = true;
    }
}
