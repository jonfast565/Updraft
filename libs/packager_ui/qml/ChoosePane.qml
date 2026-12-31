import QtQuick
import Updraft.Style

// Where a file or folder is dropped or chosen, and what is shown while it is looked at.
FocusScope {
    id: place
    required property PackagerDesk desk
    property bool inviting: false      // something that can be dropped is over it
    readonly property bool looking: desk.stage === PackagerDesk.Looking
    function begin(): void {
        file.forceActiveFocus();
    }
    Rectangle {
        anchors {
            fill: parent
            margins: Theme.pad
        }
        color: "transparent"
        border.width: 1
        border.color: place.inviting ? Theme.accent : Theme.line
    }
    Column {
        visible: !place.looking
        anchors.centerIn: parent
        width: Math.min(360, parent.width - 60)
        spacing: 6
        UIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 32
            height: 32
            name: UIcon.Package
            color: place.inviting ? Theme.accent : Theme.muted
        }
        UText {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Drop a file or folder")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
        }
        UText {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            color: Theme.muted
            text: qsTr("Installer, disk image, app, archive, script or plain files")
        }
        Item {
            width: 1
            height: 4
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            UButton {
                id: file
                objectName: "chooseFile"
                focus: true
                kind: "main"
                text: qsTr("Choose file…")
                onClicked: place.desk.chooseFile()
            }
            UButton {
                objectName: "chooseFolder"
                text: qsTr("Choose folder…")
                onClicked: place.desk.chooseFolder()
            }
        }
    }
    WorkLine {
        visible: place.looking
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 60)
        desk: place.desk
    }
}
