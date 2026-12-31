pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// Machines that came to the same thing, and what one of them printed.
Item {
    id: view
    required property ResultsBoard board
    Row {
        id: ignoring
        visible: view.board.byOutput
        x: Theme.pad
        height: visible ? Theme.control + 8 : 0
        spacing: 14
        UText {
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Ignore")
            color: Theme.muted
        }
        UCheck {
            objectName: "ignoreBlanks"
            height: Theme.control
            text: qsTr("trailing blanks")
            Accessible.name: qsTr("Ignore trailing blanks")
            on: view.board.ignoreBlanks
            onClicked: view.board.ignoreBlanks = !view.board.ignoreBlanks
        }
        UCheck {
            objectName: "ignoreNames"
            height: Theme.control
            text: qsTr("machine names")
            Accessible.name: qsTr("Ignore machine names")
            on: view.board.ignoreNames
            onClicked: view.board.ignoreNames = !view.board.ignoreNames
        }
        UField {
            objectName: "ignoreValues"
            width: 220
            text: view.board.ignoreValues
            placeholderText: qsTr("also: serial=*, pid *")
            Accessible.name: qsTr("Ignore the values after these words")
            onTextEdited: view.board.ignoreValues = text
        }
    }
    Rectangle {
        anchors.top: ignoring.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    UList {
        id: list
        objectName: "resultsGroups"
        anchors {
            top: ignoring.bottom
            topMargin: 1
            bottom: parent.bottom
        }
        width: edge.size
        name: qsTr("Groups of machines")
        model: view.board.groups
        chosen: view.board.group
        onPicked: key => view.board.group = key
        delegate: UListRow {
            required text
            required line
            required tone
            selected: key === (ListView.view as UList)?.chosen
        }
    }
    Rectangle {
        x: list.width
        anchors {
            top: ignoring.bottom
            bottom: parent.bottom
        }
        width: 1
        color: Theme.line
    }
    UGrip {
        id: edge
        objectName: "groupsEdge"
        keptAs: "result-groups"
        about: qsTr("Width of the groups")
        at: list.width
        standard: Math.max(260, view.width * 0.38)
        least: 180
        most: Math.max(standard, view.width - 260)
    }
    Column {
        id: facts
        anchors {
            left: list.right
            right: parent.right
            top: ignoring.bottom
            leftMargin: 11
            rightMargin: Theme.pad
            topMargin: 8
        }
        spacing: 6
        UText {
            objectName: "groupNames"
            width: parent.width
            text: view.board.groupNames
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        Flow {
            width: parent.width
            spacing: 12
            USelect {
                objectName: "groupMachine"
                width: 200
                model: view.board.groupMachines
                currentIndex: view.board.groupMachine
                Accessible.name: qsTr("Machine of the group to show")
                onActivated: index => view.board.groupMachine = index
            }
            UCheck {
                objectName: "groupCompare"
                height: Theme.control
                text: qsTr("Difference from the largest group")
                on: view.board.compare
                enabled: view.board.canCompare
                onClicked: view.board.compare = !view.board.compare
            }
            UText {
                visible: !view.board.canCompare
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                text: view.board.whyNotCompare
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
    }
    PlainPane {
        objectName: "groupText"
        anchors {
            left: facts.left
            right: facts.right
            top: facts.bottom
            bottom: parent.bottom
            topMargin: 8
            bottomMargin: 10
        }
        text: view.board.groupText
        about: view.board.group + view.board.groupMachine + view.board.compare
        name: qsTr("Output of the group")
    }
}
