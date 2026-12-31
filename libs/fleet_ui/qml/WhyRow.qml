import QtQuick
import Updraft.Style

// A button, and beside it why it is off.
Item {
    id: row
    property alias text: act.text
    property alias kind: act.kind
    property string why
    property string name
    property string about          // said instead while it is on
    signal clicked
    implicitHeight: Math.max(act.height, said.height)
    UButton {
        id: act
        objectName: row.name
        enabled: row.why === ""
        why: row.why
        onClicked: row.clicked()
    }
    UText {
        id: said
        objectName: row.name + "Why"
        anchors {
            left: act.right
            leftMargin: 10
            right: parent.right
            verticalCenter: act.verticalCenter
        }
        text: row.why !== "" ? row.why : row.about
        color: Theme.muted
        font.pixelSize: Theme.small
    }
}
