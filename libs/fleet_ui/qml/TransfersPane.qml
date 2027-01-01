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
