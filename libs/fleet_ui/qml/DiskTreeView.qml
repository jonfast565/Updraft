pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// The folders of a machine as a tree: + opens one, − closes it, and a click shows what is in it. The keyboard does the same with the arrow
// keys, + and −. While folders are searched for, only those that were found, and what leads to them.
UList {
    id: view
    required property DiskDesk desk
    readonly property DiskTree tree: desk.tree
    readonly property DiskFinder finder: desk.finder
    readonly property bool finds: finder.active
    objectName: "tree"
    name: qsTr("Folders")
    model: finds ? finder.rows : tree.rows
    chosen: desk.folder.path
    Accessible.role: Accessible.Tree
    onPicked: key => {
        if (!(finds ? finder.more(key) : tree.more(key))) {
            desk.go(key);
        }
    }
    onContentYChanged: Qt.callLater(watch)
    onHeightChanged: Qt.callLater(watch)
    // What is left out above and below comes when its row is in sight.
    function watch(): void {
        const first = indexAt(1, contentY + 1);
        const last = indexAt(1, contentY + height - 1);
        if (count <= 0 || height <= 0) {
            return;
        }
        if (finds) {
            finder.watch(Math.max(0, first), last < 0 ? count - 1 : last);
        } else {
            tree.watch(Math.max(0, first), last < 0 ? count - 1 : last);
        }
    }
    onChosenChanged: Qt.callLater(follow)
    onFindsChanged: {
        followed = "";
        Qt.callLater(follow);
    }
    onCountChanged: {
        Qt.callLater(follow);
        Qt.callLater(watch);
    }
    property string followed
    Connections {
        target: view.tree
        function onLeadingChanged(): void {
            Qt.callLater(view.follow);
        }
    }
    onMovementStarted: followed = chosen
    // While the folders around the way still come, and no longer: who scrolls away afterwards is left alone.
    function follow(): void {
        const row = at();
        if (!finds && row >= 0 && followed !== chosen) {
            followed = tree.leading ? "" : chosen;
            forceLayout();
            positionViewAtIndex(row, ListView.Contain);
        }
    }
    Keys.onEscapePressed: event => {
        event.accepted = finds;
        finder.clear();
    }
    Keys.onRightPressed: {
        if (!finds) {
            tree.open(chosen, true);
        }
    }
    Keys.onLeftPressed: {
        if (finds) {
            return;
        }
        const above = tree.back(chosen);
        if (above !== "") {
            desk.go(above);
        }
    }
    Keys.onPressed: event => {
        if (!finds && (event.text === "+" || event.text === "-")) {
            tree.open(chosen, event.text === "+");
            event.accepted = true;
        }
    }
    delegate: UListRow {
        id: row
        required property int depth
        required property int sign
        required property int glyph
        required text
        objectName: "branch-" + key
        selected: key === view.chosen
        Accessible.role: Accessible.TreeItem
        Accessible.description: !isBranch ? "" : sign === DiskTree.Plus ? qsTr("closed") : qsTr("open")
        readonly property bool isBranch: sign === DiskTree.Plus || sign === DiskTree.Minus
        opacity: sign === DiskTree.Way && !selected ? 0.65 : 1
        onDoubleClicked: {
            if (isBranch) {
                view.tree.toggle(key);
            }
        }
        lead: Row {
            leftPadding: row.depth * 12
            spacing: 6
            Item {
                objectName: "sign-" + row.key
                width: 15
                height: 20
                visible: !view.finds
                anchors.verticalCenter: parent.verticalCenter
                Rectangle {
                    visible: row.isBranch
                    anchors.centerIn: parent
                    width: 11
                    height: 11
                    color: over.hovered ? Theme.hover : Theme.page
                    border.width: 1
                    border.color: Theme.edge
                    Rectangle {
                        anchors.centerIn: parent
                        width: 5
                        height: 1
                        color: Theme.ink
                    }
                    Rectangle {
                        visible: row.sign === DiskTree.Plus
                        anchors.centerIn: parent
                        width: 1
                        height: 5
                        color: Theme.ink
                    }
                }
                HoverHandler {
                    id: over
                }
                MouseArea {
                    enabled: row.isBranch
                    anchors.fill: parent
                    anchors.margins: -3
                    onClicked: view.tree.toggle(row.key)
                }
            }
            UIcon {
                anchors.verticalCenter: parent.verticalCenter
                width: 16
                height: 16
                name: row.glyph
                color: row.selected ? Theme.accent : Theme.muted
            }
        }
    }
}
