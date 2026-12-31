pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// Who it is for: chosen machines, host groups or every machine, and nobody until one says so.
Column {
    id: picker
    required property TargetModel model
    property bool named: false      // machines only
    property int tall: 210
    spacing: 6
    UChoice {
        objectName: "targetKind"
        visible: !picker.named
        name: qsTr("For")
        options: [qsTr("Chosen machines"), qsTr("Host groups"), qsTr("Every machine")]
        current: picker.model.kind - 1
        onPicked: index => picker.model.kind = index + 1
    }
    Column {
        visible: picker.model.kind === TargetModel.Chosen
        width: parent.width
        spacing: 4
        UField {
            objectName: "machineSearch"
            width: parent.width
            placeholderText: qsTr("Name, group, tag or platform")
            text: picker.model.search
            Accessible.name: qsTr("Search machines")
            onTextEdited: picker.model.search = text
        }
        Rectangle {
            width: parent.width
            height: picker.tall
            color: Theme.page
            border.width: list.activeFocus ? 2 : 1
            border.color: list.activeFocus ? Theme.accent : Theme.line
            TickList {
                id: list
                objectName: "machineTicks"
                anchors {
                    fill: parent
                    margins: 1
                }
                name: qsTr("Machines")
                model: picker.model.machines
                onToggled: key => picker.model.toggle(key)
            }
            UText {
                anchors.centerIn: parent
                visible: list.count === 0
                text: picker.model.total === 0 ? qsTr("No machines yet") : qsTr("No match")
                color: Theme.muted
            }
        }
        Item {
            width: parent.width
            height: Theme.control
            Row {
                spacing: 4
                UButton {
                    objectName: "tickShown"
                    x: -7
                    kind: "quiet"
                    enabled: list.count > 0
                    text: picker.model.allShown ? qsTr("Untick all shown") : qsTr("Tick all shown")
                    onClicked: picker.model.tickShown()
                }
                UCheck {
                    objectName: "onlyTicked"
                    text: qsTr("Only ticked")
                    on: picker.model.onlyTicked
                    onClicked: picker.model.onlyTicked = !picker.model.onlyTicked
                }
            }
            UText {
                objectName: "tickedCount"
                anchors {
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                }
                text: qsTr("%1 of %2").arg(picker.model.ticked).arg(picker.model.total)
                color: Theme.muted
                wrapMode: Text.NoWrap
            }
        }
    }
    PickList {
        visible: picker.model.kind === TargetModel.Groups
        width: parent.width
        label: qsTr("Host groups")
        adds: false
        tall: 240
        model: picker.model.groups
    }
    UText {
        visible: picker.model.kind === TargetModel.Groups && picker.model.groups.rows.count === 0
        text: qsTr("No machine is in a group.")
        color: Theme.muted
    }
}
