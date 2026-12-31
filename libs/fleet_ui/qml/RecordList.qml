pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// The entries of a form, each with what is wrong with it, and what can be done with the list.
Column {
    id: side
    required property RecordForm form
    property real scrolled        // how far the fields beside it are: it stays in view
    property real room: 400
    y: Math.max(0, Math.min(scrolled, parent.height - height))
    spacing: 4
    UText {
        width: parent.width
        text: side.form.listName
        font.weight: Font.Medium
    }
    Rectangle {
        width: parent.width
        height: Math.max(Theme.row, Math.min(232, side.room - 130, list.contentHeight)) + 2
        color: Theme.page
        border.width: list.activeFocus ? 2 : 1
        border.color: list.activeFocus ? Theme.accent : Theme.line
        UList {
            id: list
            objectName: "records"
            anchors {
                fill: parent
                margins: 1
            }
            bottomMargin: 0
            name: side.form.listName
            model: side.form.records
            chosen: side.form.record
            onPicked: key => side.form.choose(key)
            onChosenChanged: Qt.callLater(show)
            onHeightChanged: Qt.callLater(show)
            function show(): void {
                for (let i = 0; i < count; ++i) {
                    if ((itemAtIndex(i) as UListRow)?.key === chosen) {
                        return positionViewAtIndex(i, ListView.Contain);
                    }
                }
                if (side.form.record !== "") {
                    positionViewAtEnd();
                }
            }
            delegate: UListRow {
                required text
                required line
                required tone
                objectName: "record-" + key
                selected: key === list.chosen
            }
        }
        UText {
            visible: list.count === 0
            anchors.centerIn: parent
            text: qsTr("Nothing yet")
            color: Theme.muted
        }
    }
    Flow {
        width: parent.width
        UButton {
            objectName: "addRecord"
            kind: "quiet"
            text: qsTr("Add")
            enabled: side.form.whyNotAdd === ""
            why: side.form.whyNotAdd
            onClicked: side.form.add()
        }
        UButton {
            objectName: "duplicateRecord"
            kind: "quiet"
            visible: list.count > 0
            text: qsTr("Duplicate")
            enabled: side.form.whyNotAdd === ""
            why: side.form.whyNotAdd
            onClicked: side.form.duplicate()
        }
        UButton {
            objectName: "removeRecord"
            kind: "quiet"
            visible: list.count > 0
            text: qsTr("Remove")
            onClicked: side.form.remove()
        }
        UButton {
            objectName: "openFile"
            kind: "quiet"
            text: qsTr("Open…")
            onClicked: side.form.open()
        }
        UButton {
            objectName: "saveFile"
            kind: "quiet"
            text: qsTr("Save as…")
            enabled: side.form.problem === ""
            why: side.form.problem
            onClicked: side.form.save()
        }
    }
    UText {
        objectName: "recordsFull"
        width: parent.width
        visible: text !== ""
        text: side.form.whyNotAdd
        color: Theme.muted
        font.pixelSize: Theme.small
    }
    UText {
        objectName: "recordsNote"
        width: parent.width
        visible: text !== ""
        text: side.form.note
        color: side.form.noteBad ? Theme.tones[5] : Theme.muted
        font.pixelSize: Theme.small
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        Accessible.role: side.form.noteBad ? Accessible.AlertMessage : Accessible.StaticText
        Accessible.name: text
    }
    UButton {
        objectName: "undoRecord"
        visible: side.form.undoable
        kind: "quiet"
        text: qsTr("Undo")
        onClicked: side.form.undo()
    }
}
