pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What people of the fleet have done with this computer's files right now, with a bar for each, to pause and to stop. A scope of its
// own, as the programs are.
FocusScope {
    id: view
    required property FilesAtWork files
    required property string off                // why nothing can be known
    property string chosen
    UHeader {
        id: head
        text: qsTr("Files")
        lined: true
        UText {
            objectName: "filesSummary"
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            rightPadding: 8
            text: view.files.summary
            color: Theme.muted
            wrapMode: Text.NoWrap
        }
        UBar {
            objectName: "filesBar"
            visible: view.files.count > 1 && view.files.progress >= 0
            anchors.verticalCenter: parent?.verticalCenter
            width: 160
            value: Math.max(0, view.files.progress)
            name: qsTr("All operations")
        }
    }
    UList {
        id: list
        objectName: "filesAtWork"
        anchors {
            top: head.bottom
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        visible: view.files.count > 0
        name: qsTr("Operations with files")
        model: view.files.rows
        chosen: view.chosen
        onPicked: key => view.chosen = key
        delegate: UListRow {
            id: row
            required property bool canPause
            required property bool canResume
            required property bool canStop
            required text
            required line
            required tone
            required progress
            objectName: "files-" + key
            selected: key === view.chosen
            tail: Row {
                UIconButton {
                    objectName: "hold-" + row.key
                    visible: row.canPause || row.canResume
                    glyph: row.canResume ? UIcon.Resume : UIcon.Pause
                    text: row.canResume ? qsTr("Resume") : qsTr("Pause")
                    onClicked: row.canResume ? view.files.resume(row.key) : view.files.pause(row.key)
                }
                UIconButton {
                    objectName: "stop-" + row.key
                    glyph: UIcon.Cancel
                    text: qsTr("Stop…")
                    enabled: row.canStop
                    why: qsTr("It can't be stopped safely at this step.")
                    onClicked: view.files.askToStop(row.key)
                }
            }
        }
    }
    UEmpty {
        objectName: "filesEmpty"
        anchors.fill: list
        visible: view.files.count === 0
        glyph: view.off === "" ? UIcon.Folder : UIcon.Power
        title: view.off === "" ? qsTr("Nobody is working with this computer’s files") : view.off
        text: view.off === "" ? qsTr("What the fleet gets, sends, copies or deletes here is shown while it runs, and kept in the history.") : ""
    }
    USheet {
        id: sure
        objectName: "stopFiles"
        title: view.files.question
        words: view.files.consequence
        verb: qsTr("Stop")
        danger: true
        onAccepted: view.files.stop()
    }
    Connections {
        target: view.files
        function onAsked(): void {
            sure.visible = true;
        }
    }
}
