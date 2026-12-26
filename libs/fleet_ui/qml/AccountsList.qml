pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Who may use the fleet server, or who may sign.
Item {
    id: side
    required property AccountsDesk desk
    function find(): bool {
        if (!seek.visible) return false;
        seek.forceActiveFocus(Qt.ShortcutFocusReason);
        seek.selectAll();
        return true;
    }
    readonly property bool signing: desk.view === AccountsDesk.Signing
    readonly property SignersDesk signers: desk.signers
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText { x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Accounts"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UButton { objectName: "addAccount"; visible: !side.signing; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } text: qsTr("Add…"); Accessible.name: qsTr("Add an account"); enabled: side.desk.state !== AccountsDesk.Loading && side.desk.state !== AccountsDesk.Failed; why: qsTr("The accounts are not loaded."); onClicked: side.desk.create() }
        UButton { objectName: "renewAll"; visible: side.signing && side.signers.renewals > 0; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } text: side.signers.renewText; enabled: why === ""; why: side.signers.whyNotRenew; onClicked: side.signers.renewAll() }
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
        text: side.signing ? side.signers.search : side.desk.search
        Accessible.name: side.signing ? qsTr("Search who may approve") : qsTr("Search the accounts")
        function look(wanted: string): void { if (side.signing) side.signers.search = wanted; else side.desk.search = wanted; }
        onTextEdited: look(text)
        Keys.onDownPressed: (side.signing ? signersList : accountsList).forceActiveFocus(Qt.TabFocusReason)
        Keys.onEscapePressed: look("")
    }
    component Rows: UList {
        anchors { left: parent.left; right: parent.right; top: seek.bottom; topMargin: 8; bottom: parent.bottom }
        section.property: "group"
        section.delegate: GroupHeading { required property string section; text: section }
        delegate: UListRow { required text; required line; required tone; objectName: "row-" + key; selected: key === (ListView.view as UList)?.chosen }
    }
    Rows { id: accountsList; objectName: "accounts"; visible: !side.signing; name: qsTr("Accounts"); model: side.desk.list; chosen: side.desk.chosen; onPicked: key => side.desk.chosen = key }
    Rows { id: signersList; objectName: "signers"; visible: side.signing; focus: false; name: qsTr("Who may approve"); model: side.signers.list; chosen: side.signers.chosen; onPicked: key => side.signers.chosen = key }
    UEmpty {
        id: none
        readonly property int now: side.signing ? side.signers.state : side.desk.state
        readonly property bool failed: side.signing ? now === SignersDesk.Failed : now === AccountsDesk.Failed
        readonly property bool searched: side.signing ? now === SignersDesk.NoMatch : now === AccountsDesk.NoMatch
        objectName: "noAccounts"
        anchors.fill: accountsList
        visible: side.signing ? now !== SignersDesk.Shown : now !== AccountsDesk.Shown
        glyph: failed ? UIcon.Alert : searched ? UIcon.Search : UIcon.Person
        title: failed ? (side.signing ? qsTr("Who may approve is not known") : qsTr("The accounts can’t be loaded")) : searched ? qsTr("Nothing found") : qsTr("Loading")
        text: failed ? (side.signing ? side.signers.problem : side.desk.problem) : ""
        action: failed ? qsTr("Try again") : searched ? qsTr("Clear search") : ""
        onTriggered: failed ? side.desk.retry() : seek.look("")
    }
}
