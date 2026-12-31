pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What ran on which machine, newest first. A click chooses one, with Shift or Ctrl/⌘ or the boxes several.
Item {
    id: side
    required property ScriptsDesk desk
    function find(): bool {
        if (!search.visible) {
            return false;
        }
        search.forceActiveFocus(Qt.ShortcutFocusReason);
        search.selectAll();
        return true;
    }
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Scripts")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        UButton {
            objectName: "newScript"
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("New")
            Accessible.name: qsTr("New script")
            enabled: side.desk.whyNot === ""
            why: side.desk.whyNot
            onClicked: side.desk.newScript()
        }
    }
    UChoice {
        id: kinds
        objectName: "scriptKinds"
        anchors.top: header.bottom
        x: Theme.pad - 8
        name: qsTr("Show")
        options: [qsTr("Scripts"), qsTr("All work")]
        current: side.desk.kind
        onPicked: index => side.desk.kind = index
    }
    USelect {
        id: which
        objectName: "scriptMachine"
        x: Theme.pad
        width: parent.width - 2 * x
        anchors {
            top: kinds.bottom
            topMargin: 6
        }
        model: side.desk.machines
        currentIndex: side.desk.machine
        Accessible.name: qsTr("Machine")
        onActivated: index => side.desk.machine = index
    }
    UField {
        id: search
        objectName: "scriptSearch"
        anchors {
            top: which.bottom
            topMargin: 6
        }
        x: Theme.pad
        width: parent.width - 2 * x
        visible: side.desk.search !== "" || side.desk.list.count > 0
        placeholderText: qsTr("Search")
        text: side.desk.search
        Accessible.name: qsTr("Search the scripts")
        onTextEdited: side.desk.search = text
        Keys.onDownPressed: scripts.forceActiveFocus(Qt.TabFocusReason)
        Keys.onEscapePressed: side.desk.search = ""
    }
    StaleNote {
        id: old
        anchors {
            top: search.visible ? search.bottom : which.bottom
            topMargin: visible ? 2 : 0
        }
        height: visible ? implicitHeight : 0
        x: Theme.pad
        what: qsTr("the list")
        text: side.desk.stale
        onAgain: side.desk.retry()
    }
    UList {
        id: scripts
        objectName: "scripts"
        anchors {
            left: parent.left
            right: parent.right
            top: old.visible ? old.bottom : search.visible ? search.bottom : which.bottom
            topMargin: old.visible ? 2 : 6
            bottom: foot.visible ? foot.top : parent.bottom
        }
        name: qsTr("Scripts")
        model: side.desk.list
        chosen: side.desk.cursor
        onPicked: key => side.desk.pick(key)
        Keys.onPressed: event => {
            if (event.matches(StandardKey.SelectAll)) {
                side.desk.chooseAll();
            } else if (event.key === Qt.Key_Space) {
                side.desk.toggle(side.desk.cursor);
            } else {
                return;
            }
            event.accepted = true;
        }
        delegate: UListRow {
            id: row
            required text
            required line
            required tone
            required property string when
            required property bool chosen
            objectName: "script-" + key
            end: when
            selected: chosen
            ring: key === side.desk.cursor && ((ListView.view as UList)?.keyed ?? false)
            lead: UTick {
                objectName: "tickScript-" + row.key
                text: qsTr("Choose %1").arg(row.text)
                on: row.chosen
                onClicked: side.desk.toggle(row.key)
            }
        }
    }
    UText {
        id: foot
        objectName: "scriptsKept"
        x: Theme.pad
        width: parent.width - 2 * x
        anchors.bottom: parent.bottom
        bottomPadding: 8
        visible: text !== ""
        text: side.desk.kept
        color: Theme.muted
        font.pixelSize: Theme.small
    }
}
