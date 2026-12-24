pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

Flickable {
    id: view
    required property AgentDesk desk
    contentHeight: column.height + 2 * Theme.pad
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    T.ScrollBar.vertical: UScroll {}
    Column {
        id: column
        x: Theme.pad
        y: 10
        width: Math.min(560, view.width - 2 * Theme.pad)
        spacing: 8
        UText { text: qsTr("This computer"); font.pixelSize: Theme.display; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UText { visible: facts.count === 0; text: qsTr("Unknown while the updater is not running."); color: Theme.muted }
        Column {
            width: parent.width
            spacing: 4
            Repeater {
                id: facts
                model: view.desk.facts
                Row {
                    required property var modelData
                    width: column.width
                    UText { width: 140; text: parent.modelData.label; color: Theme.muted }
                    USelectable { objectName: "fact"; width: parent.width - 140; text: parent.modelData.value; Accessible.name: parent.modelData.label + ": " + text }
                }
            }
        }
        Item { width: 1; height: 2 }
        UText { text: qsTr("Notifications"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        USwitch { objectName: "mute"; width: parent.width; text: qsTr("Mute all"); checked: view.desk.muted; onToggled: view.desk.muted = checked }
        Repeater {
            model: view.desk.notifications
            USwitch {
                required property var modelData
                objectName: "notify:" + modelData.id
                width: column.width
                text: modelData.title
                hint: modelData.hint
                enabled: !view.desk.muted
                checked: modelData.on
                onToggled: view.desk.setNotification(modelData.id, checked)
            }
        }
    }
}
