pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Who may use the fleet server, or who may approve.
Item {
    id: side
    required property AccountsDesk desk
    function find(): bool {
        if (!seek.visible) return false;
        seek.forceActiveFocus(Qt.ShortcutFocusReason);
        seek.selectAll();
        return true;
    }
    readonly property bool approving: desk.view === AccountsDesk.Approvals
    readonly property ApproversDesk approvers: desk.approvers
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText { x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Accounts"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UButton { objectName: "addAccount"; visible: !side.approving; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } text: qsTr("Add…"); Accessible.name: qsTr("Add an account"); enabled: side.desk.state !== AccountsDesk.Loading && side.desk.state !== AccountsDesk.Failed; why: qsTr("The accounts are not loaded."); onClicked: side.desk.create() }
        UButton { objectName: "renewAll"; visible: side.approving && side.approvers.renewals > 0; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } text: side.approvers.renewText; enabled: why === ""; why: side.approvers.whyNotRenew; onClicked: side.approvers.renewAll() }
    }
    UChoice {
        id: views
        objectName: "accountViews"
        anchors.top: header.bottom
        x: Theme.pad - 8
        name: qsTr("Show")
        options: [qsTr("Signing in"), qsTr("Approvals")]
        current: side.desk.view
        onPicked: index => side.desk.view = index
    }
    UInfo {
        anchors { right: parent.right; rightMargin: 6; top: views.top }
        about: qsTr("accounts")
        words: qsTr("Signing in is separate from approving. An admin can have the server approve rollouts, recalls and settings. Going back to an older version, scripts, terminals and new software need a certificate as well: see Approvals.")
    }
    UField {
        id: seek
        objectName: "accountSearch"
        anchors { top: views.bottom; topMargin: 8 }
        x: Theme.pad
        width: parent.width - 2 * x
        placeholderText: qsTr("Search")
        text: side.approving ? side.approvers.search : side.desk.search
        Accessible.name: side.approving ? qsTr("Search who may approve") : qsTr("Search the accounts")
        function look(wanted: string): void { if (side.approving) side.approvers.search = wanted; else side.desk.search = wanted; }
        onTextEdited: look(text)
        Keys.onDownPressed: (side.approving ? approversList : accountsList).forceActiveFocus(Qt.TabFocusReason)
        Keys.onEscapePressed: look("")
    }
    component Rows: UList {
        anchors { left: parent.left; right: parent.right; top: seek.bottom; topMargin: 8; bottom: parent.bottom }
        section.property: "group"
        section.delegate: GroupHeading { required property string section; text: section }
        delegate: UListRow { required text; required line; required tone; objectName: "row-" + key; selected: key === (ListView.view as UList)?.chosen }
    }
    Rows { id: accountsList; objectName: "accounts"; visible: !side.approving; name: qsTr("Accounts"); model: side.desk.list; chosen: side.desk.chosen; onPicked: key => side.desk.chosen = key }
    Rows { id: approversList; objectName: "signers"; visible: side.approving; focus: false; name: qsTr("Who may approve"); model: side.approvers.list; chosen: side.approvers.chosen; onPicked: key => side.approvers.chosen = key }
    UEmpty {
        id: none
        readonly property int now: side.approving ? side.approvers.state : side.desk.state
        readonly property bool failed: side.approving ? now === ApproversDesk.Failed : now === AccountsDesk.Failed
        readonly property bool searched: side.approving ? now === ApproversDesk.NoMatch : now === AccountsDesk.NoMatch
        objectName: "noAccounts"
        anchors.fill: accountsList
        visible: side.approving ? now !== ApproversDesk.Shown : now !== AccountsDesk.Shown
        glyph: failed ? UIcon.Alert : searched ? UIcon.Search : UIcon.Person
        title: failed ? (side.approving ? qsTr("Who may approve is not known") : qsTr("The accounts can’t be loaded")) : searched ? qsTr("Nothing found") : qsTr("Loading")
        text: failed ? (side.approving ? side.approvers.problem : side.desk.problem) : ""
        action: failed ? qsTr("Try again") : searched ? qsTr("Clear search") : ""
        onTriggered: failed ? side.desk.retry() : seek.look("")
    }
}
