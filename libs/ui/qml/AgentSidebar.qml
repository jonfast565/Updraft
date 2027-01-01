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
        UBrand {
            width: 24
            height: 24
        }
        UText {
            visible: !side.narrow
            text: "Updraft"
            font.weight: Font.DemiBold
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Column {
        id: places
        anchors {
            left: parent.left
            right: parent.right
            top: brand.bottom
            topMargin: 8
        }
        spacing: 0
        Repeater {
            model: [
                {
                    place: AgentDesk.Updates,
                    name: qsTr("Updates"),
                    glyph: UIcon.Update
                },
                {
                    place: AgentDesk.Software,
                    name: qsTr("Get software"),
                    glyph: UIcon.Overview
                },
                {
                    place: AgentDesk.History,
                    name: qsTr("History"),
                    glyph: UIcon.Clock
                },
                {
                    place: AgentDesk.Computer,
                    name: qsTr("This computer"),
                    glyph: UIcon.Computer
                },
                {
                    place: AgentDesk.Programs,
                    name: qsTr("Programs"),
                    glyph: UIcon.Activity
                },
                {
                    place: AgentDesk.Files,
                    name: qsTr("Files"),
                    glyph: UIcon.Folder
                },
                {
                    place: AgentDesk.Settings,
                    name: qsTr("Settings"),
                    glyph: UIcon.Settings
                }
            ]
            NavItem {
                required property var modelData
                objectName: "place" + modelData.place
                width: places.width
                text: modelData.name
                glyph: modelData.glyph
                narrow: side.narrow
                count: modelData.place === AgentDesk.Updates ? side.desk.updates.ready : modelData.place === AgentDesk.Files ? side.desk.files.count : 0
                checked: side.desk.place === modelData.place
                onClicked: side.desk.place = modelData.place
            }
        }
    }
    Column {
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            bottomMargin: 2
        }
        spacing: 2
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        Item {
            width: parent.width
            height: side.narrow ? 28 : Math.max(words.height + 8, 28)   // unseen, the words would still wrap
            Accessible.role: Accessible.StaticText
            Accessible.name: side.desk.state
            HoverHandler {
                id: over
            }
            UTip {
                aside: true
                shown: side.narrow && over.hovered
                text: side.desk.state
            }
            Rectangle {
                x: side.narrow ? 18 : 14
                y: side.narrow ? 10 : 7
                width: 8
                height: 8
                color: Theme.tones[side.desk.tone]
            }
            Column {
                id: words
                visible: !side.narrow
                x: 30
                y: 4
                width: parent.width - x - 8
                UText {
                    objectName: "state"
                    width: parent.width
                    text: side.desk.state
                    font.pixelSize: Theme.small
                    font.weight: Font.DemiBold
                }
                UText {
                    width: parent.width
                    visible: text !== ""
                    text: side.desk.lastCheck
                    font.pixelSize: Theme.fine
                    color: Theme.muted
                }
            }
        }
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        NavItem {
            objectName: "updraftHelp"
            width: parent.width
            visible: HelpDoor.there
            narrow: side.narrow
            glyph: UIcon.Help
            text: qsTr("Updraft Help")
            Accessible.role: Accessible.Button
            onClicked: HelpDoor.open(side.desk.helpPage())
        }
        NavItem {
            objectName: side.narrow ? "pauseIcon" : "pause"
            width: parent.width
            narrow: side.narrow
            text: side.desk.paused ? qsTr("Resume updates") : qsTr("Pause updates")
            glyph: side.desk.paused ? UIcon.Play : UIcon.Pause
            enabled: side.desk.online
            why: side.desk.off
            Accessible.role: Accessible.Button
            onClicked: side.desk.togglePause()
        }
    }
}
