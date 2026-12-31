pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The sections of Settings, each with how it stands.
Item {
    id: side
    required property SettingsDesk desk
    UText {
        id: header
        x: Theme.pad
        height: Theme.header
        verticalAlignment: Text.AlignVCenter
        text: qsTr("Settings")
        font.pixelSize: Theme.title
        font.weight: Font.Bold
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    UList {
        objectName: "sections"
        anchors {
            left: parent.left
            right: parent.right
            top: header.bottom
            bottom: parent.bottom
        }
        name: qsTr("Settings")
        model: side.desk.sections
        chosen: side.desk.chosen
        onPicked: key => side.desk.chosen = key
        delegate: UListRow {
            required text
            required line
            required tone
            objectName: "section-" + key
            selected: key === (ListView.view as UList)?.chosen
        }
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
}
