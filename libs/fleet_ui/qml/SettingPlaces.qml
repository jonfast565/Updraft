pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// For whom the fleet sets something: later ones win over earlier ones.
Item {
    id: side
    required property MachineSettingsDesk desk
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Machines")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Row {
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            visible: list.visible
            UInfo {
                anchors.verticalCenter: parent.verticalCenter
                objectName: "aboutLayers"
                about: qsTr("layers")
                article: "machine-settings"
                words: qsTr("A category overrides all machines, a group overrides a category, a later group overrides an earlier one, and a single machine overrides them all. Settings not set here come from the machine's own file, where its owner can also lock settings.")
            }
            UButton {
                objectName: "addPlace"
                text: qsTr("For…")
                Accessible.name: qsTr("Settings for a category, a group or a machine")
                onClicked: side.desk.offer()
            }
        }
    }
    UButton {
        id: approve
        objectName: "approveSettings"
        x: Theme.pad
        y: header.height + Theme.control + 8
        width: parent.width - 2 * x
        visible: list.visible && side.desk.waiting > 0
        text: side.desk.approveText
        onClicked: side.desk.askToApprove()
    }
    UList {
        id: list
        objectName: "places"
        anchors {
            left: parent.left
            right: parent.right
            top: approve.visible ? approve.bottom : header.bottom
            topMargin: approve.visible ? 6 : Theme.control
            bottom: parent.bottom
        }
        visible: side.desk.state === MachineSettingsDesk.Shown
        name: qsTr("For whom")
        model: side.desk.places
        chosen: side.desk.place
        onPicked: key => side.desk.place = key
        section.property: "group"
        section.delegate: GroupHeading {
            required property string section
            text: section
        }
        delegate: UListRow {
            required text
            required line
            objectName: "place-" + key
            selected: key === (ListView.view as UList)?.chosen
        }
    }
}
