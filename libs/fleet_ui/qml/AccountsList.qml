pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// Who may use the fleet server.
Item {
    id: side
    required property AccountsDesk desk
    function find(): bool {
        if (!seek.visible) {
            return false;
        }
        seek.forceActiveFocus(Qt.ShortcutFocusReason);
        seek.selectAll();
        return true;
    }
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            id: heading
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Accounts")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        UInfo {
            anchors {
                left: heading.right
                leftMargin: 4
                verticalCenter: parent.verticalCenter
            }
            about: qsTr("accounts")
            article: "accounts-and-roles"
            words: qsTr("Who may sign in to the fleet server. Who may approve is under Keys.")
        }
        UButton {
            objectName: "addAccount"
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("Add…")
            Accessible.name: qsTr("Add an account")
            enabled: side.desk.state !== AccountsDesk.Loading && side.desk.state !== AccountsDesk.Failed
            why: qsTr("The accounts are not loaded.")
            onClicked: side.desk.create()
        }
    }
    UField {
        id: seek
        objectName: "accountSearch"
        anchors {
            top: header.bottom
            topMargin: 4
        }
        x: Theme.pad
        width: parent.width - 2 * x
        placeholderText: qsTr("Search")
        text: side.desk.search
        Accessible.name: qsTr("Search the accounts")
        onTextEdited: side.desk.search = text
        Keys.onDownPressed: accountsList.forceActiveFocus(Qt.TabFocusReason)
        Keys.onEscapePressed: side.desk.search = ""
    }
    UList {
        id: accountsList
        objectName: "accounts"
        name: qsTr("Accounts")
        model: side.desk.list
        chosen: side.desk.chosen
        onPicked: key => side.desk.chosen = key
        anchors {
            left: parent.left
            right: parent.right
            top: seek.bottom
            topMargin: 8
            bottom: parent.bottom
        }
        section.property: "group"
        section.delegate: GroupHeading {
            required property string section
            text: section
        }
        delegate: UListRow {
            required text
            required line
            required tone
            objectName: "row-" + key
            selected: key === (ListView.view as UList)?.chosen
        }
    }
    UEmpty {
        id: none
        readonly property bool failed: side.desk.state === AccountsDesk.Failed
        readonly property bool searched: side.desk.state === AccountsDesk.NoMatch
        objectName: "noAccounts"
        anchors.fill: accountsList
        visible: side.desk.state !== AccountsDesk.Shown
        glyph: failed ? UIcon.Alert : searched ? UIcon.Search : UIcon.Person
        title: failed ? qsTr("The accounts can’t be loaded") : searched ? qsTr("Nothing found") : qsTr("Loading")
        text: failed ? side.desk.problem : ""
        action: failed ? qsTr("Try again") : searched ? qsTr("Clear search") : ""
        onTriggered: {
            if (failed) {
                side.desk.retry();
            } else {
                side.desk.search = "";
            }
        }
    }
}
