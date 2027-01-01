pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// What is in a folder of a machine, to tick and to go into, and what can be done with it. Files of this computer can be dropped on it.
Item {
    id: view
    required property DiskDesk desk
    readonly property DiskFolder folder: desk.folder
    readonly property real letter: letters.averageCharacterWidth * 1.15
    readonly property real rest: (folder.columns[1].chars + folder.columns[2].chars + folder.columns[3].chars) * letter + 3 * 12
    readonly property real first: Math.max(120, width - rest - 2 * Theme.pad - 24)
    function widthOf(column: int): real {
        return column === 0 ? first : folder.columns[column].chars * letter;
    }
    function leave(): void {
        if (folder.results) {
            desk.go(folder.path);
        } else {
            folder.search = "";
        }
    }
    FontMetrics {
        id: letters
        font.pixelSize: Theme.body
    }
    Item {
        id: upper
        width: parent.width
        height: Theme.header
        UField {
            id: search
            objectName: "folderSearch"
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(240, parent.width / 2)
            placeholderText: qsTr("Search this folder")
            text: view.folder.search
            Accessible.name: placeholderText
            onTextEdited: {
                const typed = text;
                if (view.folder.results) {
                    view.desk.go(view.folder.path);
                }
                view.folder.search = typed;
            }
            Keys.onEscapePressed: view.leave()
            onAccepted: view.desk.search(text)
        }
        UIconButton {
            id: below
            objectName: "searchBelow"
            anchors {
                left: search.right
                leftMargin: 2
                verticalCenter: parent.verticalCenter
            }
            glyph: UIcon.Search
            text: qsTr("Search here and below")
            enabled: search.text.trim() !== "" && view.folder.path !== ""
            why: view.folder.path === "" ? qsTr("Open a folder first.") : qsTr("Type a part of a name first.")
            onClicked: view.desk.search(search.text)
        }
        UCheck {
            objectName: "hidden"
            anchors {
                left: below.right
                leftMargin: 8
                verticalCenter: parent.verticalCenter
            }
            visible: !view.folder.results
            text: qsTr("Hidden ones, too")
            on: view.folder.hidden
            onClicked: view.folder.hidden = !view.folder.hidden
        }
        UIconButton {
            objectName: "refresh"
            anchors {
                right: parent.right
                rightMargin: Theme.pad - 8
                verticalCenter: parent.verticalCenter
            }
            glyph: UIcon.Refresh
            text: qsTr("Look again")
            onClicked: view.desk.refresh()
        }
    }
    Item {
        id: results
        objectName: "results"
        y: upper.height
        width: parent.width
        height: visible ? Theme.header : 0
        visible: view.folder.results
        UText {
            objectName: "found"
            anchors {
                left: parent.left
                leftMargin: Theme.pad
                right: leaving.left
                rightMargin: 12
                verticalCenter: parent.verticalCenter
            }
            text: view.folder.found
        }
        Row {
            id: leaving
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            spacing: 6
            UButton {
                objectName: "stopSearch"
                visible: view.folder.searching
                text: qsTr("Stop")
                onClicked: view.desk.endSearch()
            }
            UButton {
                objectName: "leaveSearch"
                text: qsTr("Back to the folder")
                onClicked: view.leave()
            }
        }
    }
    Row {
        id: headings
        y: upper.height + results.height
        x: Theme.pad
        height: Theme.slim
        spacing: 12
        UTick {
            objectName: "tickAll"
            width: 16
            height: parent.height
            text: view.folder.whyNotAll !== "" ? view.folder.whyNotAll : qsTr("Tick all that are shown")
            on: view.folder.allTicked
            some: view.folder.ticked > 0
            enabled: view.folder.state === DiskFolder.Filled && view.folder.whyNotAll === ""
            focusPolicy: Qt.TabFocus
            onClicked: view.folder.tickAll()
            UFocus {
                shown: parent.visualFocus
            }
        }
        Repeater {
            model: view.folder.columns
            T.AbstractButton {
                id: heading
                required property var modelData
                required property int index
                readonly property bool sorted: view.folder.sort === index
                objectName: "folderHeading" + index
                width: view.widthOf(index) - (index === 0 ? 4 : 0)
                height: Theme.slim
                text: modelData.text
                focusPolicy: Qt.TabFocus
                onClicked: view.folder.sortBy(index)
                Accessible.role: Accessible.ColumnHeader
                Accessible.name: text
                Accessible.description: sorted ? view.folder.down ? qsTr("Sorted, largest first") : qsTr("Sorted, smallest first") : ""
                contentItem: UText {
                    text: heading.text + (heading.sorted ? view.folder.down ? " ↓" : " ↑" : "")
                    font.weight: Font.DemiBold
                    color: heading.sorted ? Theme.ink : Theme.muted
                    horizontalAlignment: heading.index === 1 ? Text.AlignRight : Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
                background: UFocus {
                    shown: heading.visualFocus
                }
            }
        }
    }
    Rectangle {
        id: line
        anchors.top: headings.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    UList {
        id: list
        objectName: "folder"
        property real kept: 0        // where it stood before the same folder was read again
        property string of: ""
        anchors {
            top: line.bottom
            bottom: note.top
            left: parent.left
            right: parent.right
        }
        visible: view.folder.state === DiskFolder.Filled
        name: qsTr("What is in the folder")
        model: view.folder
        chosen: view.folder.chosen
        reuseItems: true
        onPicked: key => view.folder.choose(key)
        Keys.onReturnPressed: view.desk.openRow(chosen)
        Keys.onEnterPressed: view.desk.openRow(chosen)
        Keys.onSpacePressed: view.folder.tick(chosen)
        Keys.onLeftPressed: view.desk.up()
        onContentYChanged: Qt.callLater(watch)
        onHeightChanged: Qt.callLater(watch)
        onCountChanged: Qt.callLater(watch)
        // Only the pages around what is in sight are here.
        function watch(): void {
            const first = indexAt(1, contentY + 1);
            const last = indexAt(1, contentY + height - 1);
            if (count > 0 && height > 0) {
                view.folder.watch(Math.max(0, first), last < 0 ? count - 1 : last);
            }
        }
        Connections {
            target: view.folder
            function onPlaced(row: int): void {
                list.forceLayout();
                list.positionViewAtIndex(row, ListView.Contain);
            }
            function onModelAboutToBeReset(): void {
                list.kept = list.of === view.folder.path ? list.contentY : 0;
            }
            function onModelReset(): void {
                list.contentY = list.of === view.folder.path ? Math.max(0, Math.min(list.kept, list.contentHeight - list.height)) : 0;
                list.of = view.folder.path;
            }
        }
        delegate: UListRow {
            id: row
            required property var cells
            required property int glyph
            required property bool ticked
            required property bool faint
            required property bool folder
            objectName: "entry-" + key
            text: ""
            selected: key === view.folder.chosen
            Accessible.name: key === "" ? qsTr("Loading") : cells.filter(s => s !== "").join(", ") + (ticked ? ", " + qsTr("ticked") : "")
            onDoubleClicked: view.desk.openRow(key)
            lead: Row {
                spacing: 12
                UTick {
                    objectName: "tick-" + row.key
                    visible: row.key !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Tick %1").arg(row.cells[0])
                    on: row.ticked
                    onClicked: view.folder.tick(row.key)
                }
                Item {
                    width: view.widthOf(0) - 4
                    height: label.height
                    UIcon {
                        id: mark
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16
                        height: 16
                        name: row.glyph
                        color: row.folder ? Theme.accent : Theme.muted
                    }
                    UText {
                        id: label
                        anchors {
                            left: mark.right
                            leftMargin: 8
                            right: parent.right
                        }
                        text: row.cells[0]
                        color: row.faint ? Theme.muted : Theme.ink
                        elide: Text.ElideMiddle
                        wrapMode: Text.NoWrap
                    }
                }
                Repeater {
                    model: 3
                    UText {
                        required property int index
                        width: view.widthOf(index + 1)
                        text: row.cells[index + 1]
                        color: Theme.muted
                        horizontalAlignment: index === 0 ? Text.AlignRight : Text.AlignLeft
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                    }
                }
            }
        }
    }
    UEmpty {
        objectName: "folderEmpty"
        anchors.fill: list
        visible: view.folder.state !== DiskFolder.Filled
        glyph: view.folder.state === DiskFolder.Failed ? UIcon.Alert : view.folder.state === DiskFolder.NoMatch ? UIcon.Search : UIcon.Folder
        title: ({
                [DiskFolder.Loading]: view.folder.searching ? qsTr("Searching") : qsTr("Loading"),
                [DiskFolder.NoMatch]: view.folder.search === "" ? qsTr("Only hidden ones") : qsTr("Nothing found"),
                [DiskFolder.Failed]: qsTr("This folder can’t be shown")
            })[view.folder.state] ?? qsTr("An empty folder")
        text: view.folder.state === DiskFolder.Failed ? view.folder.note : ""
        action: view.folder.state !== DiskFolder.NoMatch ? "" : view.folder.search === "" ? qsTr("Show them") : qsTr("Clear the search")
        onTriggered: {
            if (view.folder.search === "") {
                view.folder.hidden = true;
            } else {
                view.leave();
            }
        }
    }
    ToneNote {
        id: note
        objectName: "folderNote"
        anchors.bottom: carried.top
        x: Theme.pad
        width: parent.width - 2 * x
        height: visible ? implicitHeight + 6 : 0
        text: view.folder.state === DiskFolder.Filled ? view.folder.note : ""
        tone: 4
    }
    Rectangle {
        id: carried
        objectName: "carried"
        anchors.bottom: foot.top
        width: parent.width
        height: visible ? Math.max(Theme.control, what.height) + 12 : 0
        visible: view.desk.carried !== ""
        color: Theme.tints[2]
        UText {
            id: what
            anchors {
                left: parent.left
                leftMargin: Theme.pad
                right: answers.left
                rightMargin: 12
                verticalCenter: parent.verticalCenter
            }
            text: view.desk.carried
        }
        Row {
            id: answers
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            spacing: 6
            UButton {
                objectName: "copyHere"
                text: qsTr("Copy here")
                enabled: view.desk.whyNotCopyHere === ""
                why: view.desk.whyNotCopyHere
                onClicked: view.desk.putHere(false)
            }
            UButton {
                objectName: "moveHere"
                text: qsTr("Move here")
                enabled: view.desk.whyNotCopyHere === ""
                why: view.desk.whyNotCopyHere
                onClicked: view.desk.putHere(true)
            }
            UButton {
                objectName: "dropCarried"
                kind: "quiet"
                text: qsTr("Cancel")
                onClicked: view.desk.dropCarried()
            }
        }
    }
    Column {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        spacing: 8
        bottomPadding: 10
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        USelectable {
            objectName: "folderAbout"
            x: Theme.pad
            width: parent.width - 2 * x
            visible: text !== ""
            text: view.folder.about
            wrapMode: TextEdit.WrapAnywhere
            font.pixelSize: Theme.small
            Accessible.name: qsTr("What is ticked or chosen: %1").arg(text)
        }
        Flow {
            x: Theme.pad
            width: parent.width - 2 * x
            spacing: 6
            UButton {
                objectName: "get"
                text: qsTr("Download…")
                enabled: view.desk.whyNotGet === ""
                why: view.desk.whyNotGet
                onClicked: view.desk.get()
            }
            UButton {
                id: send
                objectName: "sendHere"
                text: qsTr("Send here")
                menu: true
                enabled: view.desk.whyNotPut === ""
                why: view.desk.whyNotPut
                onClicked: kinds.popup(send, 0, send.height + 2)
                UMenu {
                    id: kinds
                    UMenuItem {
                        objectName: "sendFiles"
                        text: qsTr("Files…")
                        onTriggered: view.desk.sendFiles()
                    }
                    UMenuItem {
                        objectName: "sendFolder"
                        text: qsTr("A folder…")
                        onTriggered: view.desk.sendFolder()
                    }
                }
            }
            UButton {
                objectName: "carry"
                text: qsTr("Copy or move")
                enabled: view.desk.whyNotTake === ""
                why: view.desk.whyNotTake
                onClicked: view.desk.carry()
            }
            UButton {
                objectName: "newFolder"
                text: qsTr("New folder…")
                enabled: view.desk.whyNotPut === ""
                why: view.desk.whyNotPut
                onClicked: view.desk.askNewFolder()
            }
            UButton {
                objectName: "rename"
                text: qsTr("Rename…")
                enabled: view.desk.whyNotRename === ""
                why: view.desk.whyNotRename
                onClicked: view.desk.askRename()
            }
            UButton {
                objectName: "delete"
                text: qsTr("Delete…")
                enabled: view.desk.whyNotTake === ""
                why: view.desk.whyNotTake
                onClicked: view.desk.askDelete()
            }
            UButton {
                objectName: "onMore"
                text: qsTr("On more machines…")
                enabled: view.desk.whyNotGet === ""
                why: view.desk.whyNotGet
                onClicked: view.desk.onMore()
            }
        }
        UText {
            objectName: "folderWhy"
            x: Theme.pad
            width: parent.width - 2 * x
            visible: text !== ""
            text: view.desk.whyNotChange !== "" ? view.desk.whyNotChange : view.desk.whyNotTake
            font.pixelSize: Theme.small
            color: Theme.muted
        }
    }
    DropArea {
        id: landing
        anchors.fill: parent
        enabled: view.desk.whyNotPut === ""
        onEntered: drag => drag.accepted = drag.hasUrls
        onDropped: drop => {
            if (drop.hasUrls) {
                view.desk.sendUrls(drop.urls);
                drop.accept(Qt.CopyAction);
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: landing.containsDrag
        color: "transparent"
        border.width: 2
        border.color: Theme.accent
    }
}
