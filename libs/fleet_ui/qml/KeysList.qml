pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// Every key of the fleet, what needs somebody first.
Item {
    id: side
    required property KeysDesk desk
    function find(): bool {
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
            text: qsTr("Keys")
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
            about: qsTr("keys")
            article: "keys"
            words: qsTr("The main key decides who may approve. Approval keys approve what machines do. Access keys let programs use this server.")
        }
        UButton {
            objectName: "newKey"
            kind: "main"
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("New key…")
            onClicked: side.desk.fresh.begin()
        }
    }
    UField {
        id: seek
        objectName: "keySearch"
        anchors {
            top: header.bottom
            topMargin: 4
        }
        x: Theme.pad
        width: parent.width - 2 * x
        placeholderText: qsTr("Search")
        text: side.desk.search
        Accessible.name: qsTr("Search the keys")
        onTextEdited: side.desk.search = text
        Keys.onDownPressed: rows.forceActiveFocus(Qt.TabFocusReason)
        Keys.onEscapePressed: side.desk.search = ""
    }
    UList {
        id: rows
        objectName: "keys"
        anchors {
            left: parent.left
            right: parent.right
            top: seek.bottom
            topMargin: 8
            bottom: foot.top
            bottomMargin: 6
        }
        name: qsTr("Keys")
        model: side.desk.list
        chosen: side.desk.chosen
        onPicked: key => side.desk.chosen = key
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
        objectName: "noKeyFound"
        anchors.fill: rows
        visible: side.desk.list.count === 0
        glyph: UIcon.Search
        title: qsTr("Nothing found")
        action: qsTr("Clear search")
        onTriggered: side.desk.search = ""
    }
    Flow {
        id: foot
        anchors {
            left: parent.left
            leftMargin: Theme.pad
            right: parent.right
            rightMargin: Theme.pad
            bottom: parent.bottom
            bottomMargin: 8
        }
        spacing: 8
        UButton {
            objectName: "lostKey"
            text: qsTr("Lost or stolen")
            onClicked: side.desk.showLost()
        }
        UButton {
            objectName: "renewAll"
            visible: side.desk.admin && side.desk.approvers.renewals > 0
            text: side.desk.approvers.renewText
            enabled: why === ""
            why: side.desk.approvers.whyNotRenew
            onClicked: side.desk.approvers.renewAll()
        }
    }
}
