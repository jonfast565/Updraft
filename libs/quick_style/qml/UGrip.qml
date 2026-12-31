import QtQuick

// The edge between two panes, to pull with the mouse or move with the arrow keys. It says how large its pane is (`size`);
// a double click gives the usual size back. What a person chose is kept, and gives way where the window has no room for it.
Item {
    id: grip
    required property string keptAs       // what its size is kept under
    required property string about      // its name, as in "Width of the list"
    required property real at           // where the edge is in the parent
    property bool flat: false           // the edge lies flat: it goes up and down
    property bool after: false          // the pane is to the right of it, or below
    property real standard: 200
    property real least: 120
    property real most: 10000
    property real foldBelow: 0          // pulled below that it folds
    property real foldedTo: 0
    readonly property bool folded: PaneSizes.folded.includes(keptAs)
    readonly property real size: Math.round(Math.max(Math.min(least, standard), Math.min(most, PaneSizes.sizes[keptAs] ?? standard)))
    function to(wanted: real): void {
        if (wanted < foldBelow) {
            PaneSizes.fold(keptAs, true);
        } else {
            PaneSizes.set(keptAs, Math.max(least, Math.min(most, wanted)));
        }
    }
    function step(by: real): void {
        to(folded ? (by > 0 ? size : 0) : size + by);
        PaneSizes.save();
    }
    z: 5
    x: flat ? 0 : at - 3
    y: flat ? at - 3 : 0
    width: flat ? parent.width : 7
    height: flat ? 7 : parent.height
    activeFocusOnTab: true
    Accessible.role: Accessible.Splitter
    Accessible.name: about
    Accessible.focusable: true
    Keys.onPressed: event => {
        const forth = event.key === (flat ? Qt.Key_Down : Qt.Key_Right), back = event.key === (flat ? Qt.Key_Up : Qt.Key_Left);
        if (!forth && !back) {
            return;
        }
        step(forth === after ? -16 : 16);
        event.accepted = true;
    }
    Rectangle {
        visible: mouse.containsMouse || mouse.pressed || grip.activeFocus
        x: grip.flat ? 0 : 2
        y: grip.flat ? 2 : 0
        width: grip.flat ? parent.width : 3
        height: grip.flat ? 3 : parent.height
        color: mouse.pressed || grip.activeFocus ? Theme.accent : Theme.edge
    }
    MouseArea {
        id: mouse
        property real from
        property real start
        property real before            // its size: what it opens to again after folding
        property bool moved: false
        function place(event: var): real {
            const p = mapToItem(grip.parent, event.x, event.y);
            return grip.flat ? p.y : p.x;
        }
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: grip.flat ? Qt.SplitVCursor : Qt.SplitHCursor
        onPressed: event => {
            from = place(event);
            before = grip.size;
            start = grip.folded ? grip.foldedTo : grip.size;
            moved = false;
        }
        onPositionChanged: event => {
            if (!pressed) {
                return;
            }
            const by = place(event) - from;
            if (!moved && Math.abs(by) < 3) {
                return;
            }
            moved = true;
            const wanted = start + (grip.after ? -by : by);
            if (wanted < grip.foldBelow) {
                PaneSizes.set(grip.keptAs, before);
            }
            grip.to(wanted);
        }
        onReleased: {
            if (moved) {
                PaneSizes.save();
            }
        }
        onDoubleClicked: PaneSizes.reset(grip.keptAs)
    }
}
