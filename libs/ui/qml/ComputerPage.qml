pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

Flickable {
    id: view
    required property AgentDesk desk
    signal colorsAsked
    Binding { target: view.desk.health; property: "shown"; value: view.visible }
    contentHeight: column.height + Theme.pad
    boundsBehavior: Flickable.StopAtBounds
    clip: true
    T.ScrollBar.vertical: UScroll {}
    Column {
        id: column
        width: view.width
        Item {
            width: parent.width
            height: Theme.header
            UText { x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: qsTr("This computer"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
            UButton { objectName: "colorsOpen"; anchors { right: parent.right; rightMargin: Theme.pad; verticalCenter: parent.verticalCenter } text: qsTr("Colors…"); onClicked: view.colorsAsked() }
        }
        HealthView { width: parent.width; visible: view.desk.health.offered; health: view.desk.health }
        GroupHeading { visible: view.desk.health.offered && facts.count > 0; text: qsTr("About") }
        UText { x: Theme.pad; visible: facts.count === 0 && !view.desk.health.offered; text: view.desk.off; color: Theme.muted }
        Repeater {
            id: facts
            model: view.desk.facts
            UFact { required property var modelData; width: column.width; name: modelData.label; value: modelData.value }
        }
        GroupHeading { text: qsTr("Notifications") }
        USwitch { objectName: "mute"; x: Theme.pad; width: parent.width - 2 * Theme.pad; text: qsTr("Mute all"); checked: view.desk.muted; onToggled: view.desk.muted = checked }
        Repeater {
            model: view.desk.notifications
            Column {
                id: kind
                required property var modelData
                width: column.width
                topPadding: 4
                spacing: 4
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                USwitch {
                    objectName: "notify:" + kind.modelData.id
                    x: Theme.pad
                    width: parent.width - 2 * Theme.pad
                    text: kind.modelData.title
                    hint: kind.modelData.hint
                    enabled: !view.desk.muted
                    checked: kind.modelData.on
                    onToggled: view.desk.setNotification(kind.modelData.id, checked)
                }
            }
        }
    }
}
