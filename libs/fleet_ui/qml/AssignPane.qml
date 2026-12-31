pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Catalog

// One request, or one assignment and what became of it on each machine.
Item {
    id: pane
    required property AssignDesk desk
    readonly property bool shown: desk.state === AssignDesk.Shown
    Column {
        id: about
        visible: pane.shown
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        UText {
            objectName: "assignedName"
            width: parent.width
            text: pane.desk.name
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            maximumLineCount: 2
            elide: Text.ElideRight
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        USelectable {
            objectName: "requestNote"
            width: parent.width
            visible: text !== ""
            text: pane.desk.note
            wrapMode: TextEdit.Wrap
            Accessible.name: qsTr("What they wrote")
        }
        UText {
            objectName: "assignedAsks"
            width: parent.width
            visible: text !== ""
            text: pane.desk.asks
            color: Theme.tones[4]
        }
        Flow {
            width: parent.width
            spacing: 8
            UButton {
                objectName: "approve"
                visible: pane.desk.request
                kind: "main"
                text: qsTr("Approve")
                Accessible.name: qsTr("Approve %1").arg(pane.desk.name)
                enabled: pane.desk.whyNot === ""
                why: pane.desk.whyNot
                onClicked: pane.desk.answer(true)
            }
            UButton {
                objectName: "decline"
                visible: pane.desk.request
                text: qsTr("Deny")
                Accessible.name: qsTr("Deny %1").arg(pane.desk.name)
                enabled: pane.desk.whyNot === ""
                why: pane.desk.whyNot
                onClicked: pane.desk.answer(false)
            }
            UButton {
                objectName: "confirmAssigned"
                visible: pane.desk.asks !== ""
                kind: "main"
                text: qsTr("Confirm…")
                enabled: pane.desk.whyNot === ""
                why: pane.desk.whyNot
                onClicked: pane.desk.confirm()
            }
            UButton {
                objectName: "tryAssigned"
                visible: pane.desk.failed
                text: qsTr("Try again")
                enabled: pane.desk.whyNot === ""
                why: pane.desk.whyNot
                onClicked: pane.desk.again()
            }
            UButton {
                objectName: "endAssigned"
                visible: !pane.desk.request
                text: qsTr("End…")
                Accessible.name: qsTr("End %1").arg(pane.desk.name)
                enabled: pane.desk.whyNot === ""
                why: pane.desk.whyNot
                onClicked: pane.desk.end()
            }
        }
        UText {
            objectName: "whyNotAssign"
            width: parent.width
            visible: text !== ""
            text: pane.desk.whyNot
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        Column {
            x: -Theme.pad
            width: pane.width
            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
            Repeater {
                model: pane.desk.facts
                UFact {
                    required property var modelData
                    width: pane.width
                    name: modelData.label
                    value: modelData.value
                }
            }
        }
        UText {
            objectName: "assignedUntold"
            width: parent.width
            visible: text !== ""
            text: pane.desk.untold
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        UField {
            objectName: "rowSearch"
            width: Math.min(parent.width, 320)
            visible: pane.desk.rowsInAll > 5
            placeholderText: qsTr("Machine, software or state")
            text: pane.desk.rowSearch
            Accessible.name: qsTr("Search machines")
            onTextEdited: pane.desk.rowSearch = text
        }
    }
    ListView {
        id: list
        objectName: "assignedRows"
        anchors {
            left: parent.left
            right: parent.right
            top: about.bottom
            topMargin: 8
            bottom: parent.bottom
        }
        visible: pane.shown && !pane.desk.request
        clip: true
        activeFocusOnTab: false
        boundsBehavior: Flickable.StopAtBounds
        model: pane.desk.rows
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Machines")
        T.ScrollBar.vertical: UScroll {}
        delegate: UListRow {
            id: row
            required property string machine
            required property string software
            required property string said
            required tone
            objectName: "on-" + key
            width: list.width
            text: machine
            line: qsTr("%1: %2").arg(software).arg(said)
            focusPolicy: Qt.StrongFocus
            ring: visualFocus
            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed: clicked()
            Accessible.role: Accessible.Button
            onClicked: pane.desk.open(key)
            UFocus {
                shown: row.visualFocus
            }
        }
        UText {
            x: Theme.pad
            y: 4
            visible: list.count === 0
            text: pane.desk.rowSearch !== "" ? qsTr("No match") : pane.desk.rowsInAll === 0 ? qsTr("No machine has it assigned yet.") : ""
            color: Theme.muted
        }
    }
    UEmpty {
        objectName: "noAssigned"
        anchors.fill: parent
        visible: !pane.shown
        glyph: pane.desk.state === AssignDesk.Failed ? UIcon.Alert : UIcon.Folder
        title: pane.desk.title
        text: pane.desk.words
        action: pane.desk.state === AssignDesk.Failed ? qsTr("Try again") : pane.desk.state === AssignDesk.Empty && pane.desk.whyNot === "" ? qsTr("Assign…") : ""
        onTriggered: pane.desk.state === AssignDesk.Failed ? pane.desk.load() : pane.desk.create()
    }
}
