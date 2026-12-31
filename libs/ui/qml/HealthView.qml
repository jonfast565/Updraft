pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What needs attention on this computer, then its disks, memory and load.
Column {
    id: view
    required property HealthDesk health
    UWaiting {
        objectName: "healthWaiting"
        width: parent.width
        on: view.health.looking
        name: qsTr("Looking at this computer")
    }
    Row {
        x: Theme.pad
        visible: view.health.verdict !== ""
        height: Theme.control
        spacing: 8
        UIcon {
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            name: UIcon.Check
            color: Theme.tones[3]
        }
        UText {
            objectName: "verdict"
            anchors.verticalCenter: parent.verticalCenter
            text: view.health.verdict
        }
    }
    component Need: Item {
        id: need
        required property var modelData
        width: view.width
        height: words.height + 13
        Accessible.role: Accessible.StaticText
        Accessible.name: modelData.title + ". " + modelData.text
        UIcon {
            x: Theme.pad
            y: 7
            width: 16
            height: 16
            name: need.modelData.tone > 3 ? UIcon.Alert : UIcon.Info
            color: Theme.tones[need.modelData.tone]
        }
        Column {
            id: words
            x: Theme.pad + 26
            y: 6
            width: parent.width - x - Theme.pad
            UText {
                width: parent.width
                text: need.modelData.title
                font.weight: Font.DemiBold
                Accessible.ignored: true
            }
            UText {
                width: parent.width
                visible: text !== ""
                text: need.modelData.text
                color: Theme.muted
                Accessible.ignored: true
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    Repeater {
        model: view.health.needs
        Need {}
    }
    GroupHeading {
        objectName: "fleetNote"
        visible: text !== ""
        text: view.health.fleetNote
    }
    Repeater {
        model: view.health.advice
        Need {}
    }
    GroupHeading {
        visible: disks.count > 0
        text: qsTr("Space")
    }
    Repeater {
        id: disks
        model: view.health.volumes
        Item {
            id: disk
            required property var modelData
            width: view.width
            height: Math.max(26, called.height + 9)
            UText {
                id: called
                x: Theme.pad
                y: 4
                width: parent.width * 0.42 - x
                text: disk.modelData.name
                color: Theme.muted
            }
            UBar {
                x: parent.width * 0.42 + 8
                y: 5
                width: (parent.width - x - Theme.pad) * 0.5
                value: disk.modelData.share
                name: qsTr("%1 used").arg(disk.modelData.name)
            }
            UText {
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                }
                y: 4
                text: disk.modelData.text
                color: disk.modelData.full ? Theme.tones[4] : Theme.ink
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    Repeater {
        model: view.health.facts
        UFact {
            required property var modelData
            width: view.width
            name: modelData.label
            value: modelData.value
            tone: modelData.tone
        }
    }
}
