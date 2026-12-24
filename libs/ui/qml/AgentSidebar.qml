pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

Item {
    id: side
    required property AgentDesk desk
    property bool narrow: false
    Row {
        id: brand
        x: side.narrow ? 14 : 16
        y: 18
        spacing: 10
        UBrand { width: 32; height: 32 }
        UText { visible: !side.narrow; text: "Updraft"; font.pixelSize: Theme.lead; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
    }
    Column {
        id: places
        anchors { left: parent.left; right: parent.right; top: brand.bottom; margins: 10; topMargin: 20 }
        spacing: 2
        Repeater {
            model: [{ name: qsTr("Updates"), glyph: UIcon.Update }, { name: qsTr("History"), glyph: UIcon.Clock }, { name: qsTr("This computer"), glyph: UIcon.Computer }]
            NavItem {
                required property int index
                required property var modelData
                objectName: "place" + index
                width: places.width
                text: modelData.name
                glyph: modelData.glyph
                narrow: side.narrow
                count: index === AgentDesk.Updates ? side.desk.updates.ready : 0
                checked: side.desk.place === index
                onClicked: side.desk.place = index
            }
        }
    }
    Column {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 10; bottomMargin: 14 }
        spacing: 8
        Row {
            x: side.narrow ? (parent.width - width) / 2 : 8
            width: side.narrow ? 10 : parent.width - 16
            spacing: 8
            Accessible.role: Accessible.StaticText
            Accessible.name: side.desk.state
            HoverHandler { id: over }
            UTip { aside: true; shown: side.narrow && over.hovered; text: side.desk.state }
            Rectangle { id: dot; width: 8; height: 8; radius: 4; y: 5; color: Theme.tones[side.desk.tone] }
            Column {
                visible: !side.narrow
                width: parent.width - 16
                spacing: 2
                UText { objectName: "state"; width: parent.width; text: side.desk.state; font.weight: Font.DemiBold }
                UText { width: parent.width; visible: text !== ""; text: side.desk.lastCheck; font.pixelSize: Theme.small; color: Theme.muted }
            }
        }
        UButton {
            objectName: "pause"
            visible: !side.narrow
            width: parent.width
            text: side.desk.paused ? qsTr("Resume updates") : qsTr("Pause updates")
            glyph: side.desk.paused ? UIcon.Play : UIcon.Pause
            enabled: side.desk.online
            why: qsTr("The updater is not running.")
            onClicked: side.desk.togglePause()
        }
        UIconButton {
            objectName: "pauseIcon"
            visible: side.narrow
            anchors.horizontalCenter: parent.horizontalCenter
            text: side.desk.paused ? qsTr("Resume updates") : qsTr("Pause updates")
            glyph: side.desk.paused ? UIcon.Play : UIcon.Pause
            enabled: side.desk.online
            why: qsTr("The updater is not running.")
            onClicked: side.desk.togglePause()
        }
    }
}
