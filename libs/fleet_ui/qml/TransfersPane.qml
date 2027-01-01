import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// What machines do with files, without a session: all of them, one, or those of one command.
Item {
    id: pane
    required property TransfersDesk desk
    property alias title: view.title
    property alias page: view.page
    default property alias actions: view.actions
    readonly property bool shown: desk.state === TransfersDesk.Shown
    TransfersView {
        id: view
        anchors.fill: parent
        board: pane.desk.board
        nothing: ""
        Item {
            visible: pane.desk.got.saving
            width: 132
            height: Theme.control
            UBar {
                objectName: "savingBar"
                anchors.verticalCenter: parent.verticalCenter
                width: 120
                value: pane.desk.got.progress
                name: qsTr("Saving")
            }
        }
        UButton {
            objectName: "stopSaving"
            visible: pane.desk.got.saving
            text: qsTr("Stop")
            Accessible.name: qsTr("Stop saving")
            onClicked: pane.desk.got.stop()
        }
        UButton {
            objectName: "saveFiles"
            visible: pane.desk.got.ready > 0 && !pane.desk.got.saving
            text: pane.desk.got.ready === 1 ? qsTr("Save files…") : qsTr("Save files of %1 machines…").arg(pane.desk.got.ready)
            onClicked: pane.desk.got.save()
        }
        UButton {
            objectName: "addTransfer"
            visible: pane.desk.mayAdd
            text: qsTr("New…")
            Accessible.name: qsTr("New file operation")
            enabled: pane.desk.whyNot === ""
            why: pane.desk.whyNot
            onClicked: pane.desk.add()
        }
    }
    UEmpty {
        objectName: "noTransfers"
        anchors {
            fill: parent
            topMargin: pane.title === "" ? 0 : Theme.header
        }
        visible: !pane.shown
        glyph: pane.desk.state === TransfersDesk.Failed ? UIcon.Alert : UIcon.Folder
        title: pane.desk.emptyTitle
        text: pane.desk.emptyWords
        action: pane.desk.state === TransfersDesk.Failed ? qsTr("Try again") : ""
        onTriggered: pane.desk.retry()
    }
}
