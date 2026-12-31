pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// The key that is chosen, and what can be done with it.
Item {
    id: pane
    required property KeysDesk desk
    readonly property bool approving: desk.pane === KeysDesk.Approving
    readonly property int approvers: desk.approvers.state
    ApproverPane {
        anchors.fill: parent
        visible: pane.approving
        desk: pane.desk.approvers
    }
    UEmpty {
        objectName: "noApprovers"
        readonly property bool failed: pane.approvers === ApproversDesk.Failed
        anchors.fill: parent
        visible: pane.approving && pane.approvers !== ApproversDesk.Shown
        glyph: failed ? UIcon.Alert : UIcon.Lock
        title: failed ? qsTr("Who may approve is not known") : qsTr("Loading")
        text: failed ? pane.desk.approvers.problem : ""
        action: failed ? qsTr("Try again") : ""
        onTriggered: pane.desk.approvers.retry()
    }
    UText {
        id: header
        objectName: "keyTitle"
        visible: !pane.approving
        x: Theme.pad
        height: Theme.header
        verticalAlignment: Text.AlignVCenter
        text: pane.desk.title
        font.pixelSize: Theme.title
        font.weight: Font.Bold
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    Rectangle {
        visible: header.visible
        y: Theme.header
        width: parent.width
        height: 1
        color: Theme.line
    }
    Flickable {
        id: flick
        visible: header.visible
        anchors {
            fill: parent
            topMargin: Theme.header + 1
        }
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: flick.width
            bottomPadding: 16
            KeyMain {
                visible: pane.desk.pane === KeysDesk.Main
                width: parent.width
                desk: pane.desk.fleet
                root: pane.desk.savedRoot
                approvers: pane.desk.approvers
                admin: pane.desk.admin
            }
            KeysMine {
                visible: pane.desk.pane === KeysDesk.Mine
                width: parent.width
                desk: pane.desk.mine
            }
            KeysPrograms {
                visible: pane.desk.pane === KeysDesk.Programs
                width: parent.width
                desk: pane.desk.programs
            }
            KeyGitHub {
                visible: pane.desk.pane === KeysDesk.GitHub
                width: parent.width
                form: pane.desk.github
            }
            KeysMachines {
                visible: pane.desk.pane === KeysDesk.Machines
                width: parent.width
                desk: pane.desk
            }
            KeysLost {
                visible: pane.desk.pane === KeysDesk.Lost
                width: parent.width
                guide: pane.desk.lost
            }
        }
    }
    Connections {
        target: pane.desk
        function onChosenChanged(): void {
            flick.contentY = 0;
        }
    }
}
