pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// Who came in, sorted by what a person has to do about it, and the codes.
Item {
    id: side
    required property JoiningDesk desk
    function find(): void {
        seek.forceActiveFocus(Qt.ShortcutFocusReason);
        seek.selectAll();
    }
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Machines")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        UButton {
            objectName: "newCode"
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("New code…")
            enabled: side.desk.whyNotCode === ""
            why: side.desk.whyNotCode
            onClicked: side.desk.newCode()
        }
    }
    Column {
        id: above
        x: Theme.pad
        y: header.height + Theme.control + 8
        width: parent.width - 2 * x
        spacing: 6
        visible: side.desk.state === JoiningDesk.Shown || side.desk.state === JoiningDesk.NoMatch
        UField {
            id: seek
            objectName: "joiningSearch"
            width: parent.width
            placeholderText: qsTr("Search")
            text: side.desk.search
            Accessible.name: qsTr("Search machines and codes")
            onTextEdited: side.desk.search = text
            Keys.onEscapePressed: side.desk.search = ""
            Keys.onDownPressed: list.forceActiveFocus(Qt.TabFocusReason)
        }
        UButton {
            width: parent.width
            objectName: "vouchAll"
            visible: side.desk.fitting > 0
            text: side.desk.vouchAllText
            onClicked: side.desk.vouchAll()
        }
        UButton {
            width: parent.width
            objectName: "vouchNames"
            visible: side.desk.renamed > 0
            text: side.desk.vouchNamesText
            onClicked: side.desk.vouchNames()
        }
        ToneNote {
            objectName: "joiningNote"
            width: parent.width
            text: side.desk.note
            tone: 4
        }
    }
    UList {
        id: list
        objectName: "joining"
        anchors {
            left: parent.left
            right: parent.right
            top: above.bottom
            topMargin: 6
            bottom: parent.bottom
        }
        visible: side.desk.state === JoiningDesk.Shown
        name: qsTr("Joining")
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
            required end
            required tone
            objectName: "joining-" + key
            selected: key === (ListView.view as UList)?.chosen
        }
    }
    UText {
        objectName: "joiningNoMatch"
        x: Theme.pad
        anchors.top: above.bottom
        topPadding: 12
        visible: side.desk.state === JoiningDesk.NoMatch
        text: side.desk.title
        color: Theme.muted
    }
}
