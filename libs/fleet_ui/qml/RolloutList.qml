pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Staged rollouts, commands, or what waits for a second signature.
Item {
    id: side
    required property RolloutsDesk desk
    function find(): bool {
        if (!search.visible) return false;
        search.forceActiveFocus(Qt.ShortcutFocusReason);
        search.selectAll();
        return true;
    }
    readonly property int waiting: desk.commands.waiting.count
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText { x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Rollouts"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UButton { objectName: "newRollout"; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } text: qsTr("New…"); Accessible.name: qsTr("New staged rollout"); why: side.desk.staged.whyNot; enabled: side.desk.staged.whyNot === ""; onClicked: { side.desk.view = RolloutsDesk.Staged; side.desk.staged.create(); } }
    }
    UChoice {
        id: views
        objectName: "views"
        anchors.top: header.bottom
        x: Theme.pad - 8
        name: qsTr("Show")
        options: [qsTr("Staged"), qsTr("Commands"), side.waiting > 0 ? qsTr("Waiting (%1)").arg(side.waiting) : qsTr("Waiting")]
        current: side.desk.view
        onPicked: index => side.desk.view = index
    }
    UField {
        id: search
        objectName: "commandSearch"
        anchors { top: views.bottom; topMargin: 6 }
        x: Theme.pad
        width: parent.width - 2 * x
        visible: side.desk.view === RolloutsDesk.Commands && side.desk.commands.searching
        placeholderText: qsTr("Search")
        text: side.desk.commands.search
        Accessible.name: qsTr("Search the commands")
        onTextEdited: side.desk.commands.search = text
        Keys.onDownPressed: commands.forceActiveFocus(Qt.TabFocusReason)
        Keys.onEscapePressed: side.desk.commands.search = ""
    }
    component Rows: UList {
        anchors { left: parent.left; right: parent.right; top: search.visible ? search.bottom : views.bottom; topMargin: search.visible ? 6 : 0; bottom: foot.visible ? foot.top : parent.bottom }
        delegate: UListRow { required text; required line; required tone; objectName: "row-" + key; selected: key === (ListView.view as UList)?.chosen }
    }
    Rows { objectName: "staged"; visible: side.desk.view === RolloutsDesk.Staged; name: qsTr("Staged rollouts"); model: side.desk.staged.list; chosen: side.desk.staged.chosen; onPicked: key => side.desk.staged.chosen = key }
    Rows {
        id: commands
        objectName: "commands"
        visible: side.desk.view === RolloutsDesk.Commands
        name: qsTr("Commands")
        model: side.desk.commands.list
        chosen: side.desk.commands.chosen
        onPicked: key => side.desk.commands.chosen = key
        delegate: UListRow { required text; required line; required tone; required property string when; objectName: "row-" + key; end: when; selected: key === (ListView.view as UList)?.chosen }
    }
    Rows { objectName: "waiting"; visible: side.desk.view === RolloutsDesk.Waiting; name: qsTr("Waiting for a second signature"); model: side.desk.commands.waiting; chosen: side.desk.commands.chosenWaiting; onPicked: key => side.desk.commands.chosenWaiting = key }
    UText {
        id: foot
        objectName: "listNote"
        x: Theme.pad
        width: parent.width - 2 * x
        anchors.bottom: parent.bottom
        bottomPadding: 8
        visible: text !== ""
        text: side.desk.view === RolloutsDesk.Staged ? side.desk.staged.refused : side.desk.view === RolloutsDesk.Commands ? side.desk.commands.kept : side.desk.commands.waitingNote
        color: side.desk.view === RolloutsDesk.Staged ? Theme.tones[5] : Theme.muted
        font.pixelSize: Theme.small
    }
}
