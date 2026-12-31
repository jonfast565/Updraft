import QtQuick
import Updraft.Style

// Over what could not be asked for again: from when it is, and another try.
Item {
    id: note
    property alias text: words.text
    property string what          // for who can't see which list it is about
    signal again
    visible: text !== ""
    implicitWidth: words.x + words.implicitWidth + retry.width + 4
    implicitHeight: Theme.control
    UIcon {
        id: mark
        anchors.verticalCenter: parent.verticalCenter
        name: UIcon.Alert
        color: Theme.tones[4]
        width: 14
        height: 14
    }
    UText {
        id: words
        objectName: "stale"
        x: mark.width + 6
        anchors.verticalCenter: parent.verticalCenter
        font.pixelSize: Theme.small
        color: Theme.tones[4]
        wrapMode: Text.NoWrap
    }
    UButton {
        id: retry
        objectName: "staleRetry"
        anchors {
            left: words.right
            leftMargin: 4
            verticalCenter: parent.verticalCenter
        }
        kind: "quiet"
        text: qsTr("Try again")
        Accessible.name: qsTr("Load %1 again").arg(note.what)
        onClicked: note.again()
    }
}
