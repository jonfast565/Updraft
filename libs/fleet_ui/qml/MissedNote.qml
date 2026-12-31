import QtQuick
import Updraft.Style

// Machines that can't get a script, and leaving them out. Gone when there are none.
Column {
    id: note
    property string missed
    property bool canLeaveOut: false
    property bool leaveOut: false
    signal toggled
    visible: missed !== ""
    spacing: 2
    ToneNote {
        objectName: "missed"
        width: parent.width
        text: note.missed
        tone: 4
    }
    UCheck {
        objectName: "leaveOut"
        visible: note.canLeaveOut
        width: parent.width
        text: qsTr("Leave them out")
        on: note.leaveOut
        onClicked: note.toggled()
    }
}
