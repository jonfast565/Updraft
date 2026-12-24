pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

Item {
    id: side
    required property AgentDesk desk
    property bool narrow: false
    Row {
        id: brand
        x: side.narrow ? 10 : 11
        y: 8
        spacing: 8
        UBrand { width: 24; height: 24 }
        UText { visible: !side.narrow; text: "Updraft"; font.pixelSize: Theme.lead; font.weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
    }
    Column {
        id: places
        anchors { left: parent.left; right: parent.right; top: brand.bottom; topMargin: 8 }
        spacing: 0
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
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 6 }
        spacing: 2
        Item {
            width: parent.width
            height: Math.max(words.height, 28)
            Accessible.role: Accessible.StaticText
            Accessible.name: side.desk.state
            HoverHandler { id: over }
            UTip { aside: true; shown: side.narrow && over.hovered; text: side.desk.state }
            Rectangle { x: side.narrow ? 18 : 14; y: side.narrow ? 10 : 5; width: 8; height: 8; color: Theme.tones[side.desk.tone] }
            Column {
                id: words
                visible: !side.narrow
                x: 30
                width: parent.width - x - 8
                UText { objectName: "state"; width: parent.width; text: side.desk.state; font.weight: Font.DemiBold }
                UText { width: parent.width; visible: text !== ""; text: side.desk.lastCheck; font.pixelSize: Theme.small; color: Theme.muted }
            }
        }
        Rectangle { width: parent.width; height: 1; color: Theme.line }
        NavItem {
            objectName: side.narrow ? "pauseIcon" : "pause"
            width: parent.width
            narrow: side.narrow
            text: side.desk.paused ? qsTr("Resume updates") : qsTr("Pause updates")
            glyph: side.desk.paused ? UIcon.Play : UIcon.Pause
            enabled: side.desk.online
            why: qsTr("The updater is not running.")
            Accessible.role: Accessible.Button
            onClicked: side.desk.togglePause()
        }
    }
}
