pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// The services or the processes of a machine: found by a word, sorted by a heading, and what can be done with the one chosen.
Item {
    id: view
    required property ManageList list
    required property string about        // what these are: "services"
    property int toned: -1
    signal asked(string op)
    default property alias extra: more.data
    UField {
        id: search
        objectName: view.objectName + "Search"
        x: Theme.pad
        y: 10
        width: Math.min(260, parent.width - 2 * x)
        placeholderText: qsTr("Search")
        text: view.list.search
        Accessible.name: qsTr("Search %1").arg(view.about)
        onTextEdited: view.list.search = text
        Keys.onEscapePressed: view.list.search = ""
    }
    CellTable {
        id: table
        objectName: view.objectName
        anchors {
            top: search.bottom
            topMargin: 6
            bottom: foot.top
            left: parent.left
            right: parent.right
        }
        visible: view.list.state === ManageList.Filled
        name: view.about
        columns: view.list.columns
        rows: view.list.rows
        chosen: view.list.chosen
        sort: view.list.sort
        down: view.list.down
        toned: view.toned
        onPicked: key => view.list.choose(key)
        onSortAsked: column => view.list.sortBy(column)
    }
    UEmpty {
        objectName: view.objectName + "Empty"
        anchors.fill: table
        visible: view.list.state !== ManageList.Filled
        glyph: view.list.state === ManageList.Failed ? UIcon.Alert : UIcon.Search
        title: ({
                [ManageList.Loading]: qsTr("Loading"),
                [ManageList.NoMatch]: qsTr("Nothing found"),
                [ManageList.Failed]: qsTr("These can’t be shown")
            })[view.list.state] ?? qsTr("None")
        text: view.list.state === ManageList.Failed ? view.list.note : ""
        action: view.list.state === ManageList.NoMatch ? qsTr("Clear the search") : ""
        onTriggered: view.list.search = ""
    }
    Column {
        id: foot
        anchors {
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        spacing: 8
        bottomPadding: 10
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        USelectable {
            objectName: view.objectName + "About"
            x: Theme.pad
            width: parent.width - 2 * x
            visible: text !== ""
            height: Math.min(implicitHeight, 90)
            clip: true
            text: view.list.about
            wrapMode: TextEdit.WrapAnywhere
            font.pixelSize: Theme.small
            Accessible.name: qsTr("About the one chosen: %1").arg(text)
        }
        Flow {
            x: Theme.pad
            width: parent.width - 2 * x
            spacing: 6
            Repeater {
                model: view.list.acts
                UButton {
                    required property var modelData
                    objectName: "act-" + modelData.op
                    text: modelData.text
                    enabled: modelData.why === ""
                    why: modelData.why
                    onClicked: view.asked(modelData.op)
                }
            }
            Row {
                id: more
                spacing: 6
            }
        }
        UText {
            objectName: view.objectName + "Why"
            x: Theme.pad
            width: parent.width - 2 * x
            visible: text !== ""
            text: view.list.acts.length > 0 && view.list.acts.filter(a => a.op !== "let" && a.op !== "unlet").every(a => a.why !== "") ? view.list.acts[0].why : ""
            font.pixelSize: Theme.small
            color: Theme.muted
        }
    }
}
