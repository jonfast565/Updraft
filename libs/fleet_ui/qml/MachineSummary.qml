pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

Column {
    id: view
    required property MachineDetail one
    UText {
        visible: !view.one.known && view.one.stale === ""
        x: Theme.pad
        topPadding: 10
        text: qsTr("Loading")
        color: Theme.muted
    }
    GroupHeading {
        visible: note.visible
        text: qsTr("Note")
    }
    USelectable {
        id: note
        visible: text !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        text: view.one.note
        bottomPadding: 6
    }
    GroupHeading {
        visible: tags.visible
        text: qsTr("Tags")
    }
    UText {
        id: tags
        visible: text !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        text: view.one.tags.join(", ")
        bottomPadding: 6
    }
    GroupHeading {
        visible: view.one.load.length > 0
        text: qsTr("Load")
    }
    Repeater {
        model: view.one.load
        Item {
            id: load
            required property var modelData
            width: view.width
            height: 32
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("%1: %2").arg(modelData.name).arg(modelData.now)
            UText {
                x: Theme.pad
                width: 80
                anchors.verticalCenter: parent.verticalCenter
                text: load.modelData.name
                color: Theme.muted
            }
            Chart {
                id: line
                visible: load.modelData.points.length > 1
                x: 100
                width: parent.width - x - 146
                height: 24
                anchors.verticalCenter: parent.verticalCenter
                points: load.modelData.points
                name: load.modelData.name
                unit: load.modelData.unit
                high: load.modelData.high
                gap: 1800
                color: Theme.accent
                floor: Theme.line
                HoverHandler {
                    id: at
                }
                UTip {
                    shown: at.hovered
                    text: line.textAt(at.point.position.x)
                }
            }
            Rectangle {
                visible: load.modelData.share >= 0
                x: 100
                width: parent.width - x - 146
                height: 6
                anchors.verticalCenter: parent.verticalCenter
                color: "transparent"
                border.width: 1
                border.color: Theme.edge
                Rectangle {
                    width: parent.width * Math.max(0, load.modelData.share)
                    height: parent.height
                    color: load.modelData.share > 0.9 ? Theme.tones[5] : Theme.accent
                }
            }
            UText {
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                width: 124
                horizontalAlignment: Text.AlignRight
                text: load.modelData.now
                font.pixelSize: Theme.small
                wrapMode: Text.NoWrap
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    GroupHeading {
        visible: view.one.volumes.length > 0 || view.one.disks.count > 0
        text: qsTr("Disks")
    }
    Repeater {
        model: view.one.volumes
        Item {
            id: volume
            required property var modelData
            width: view.width
            height: 28
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("%1: %2").arg(modelData.name).arg(modelData.now)
            UText {
                x: Theme.pad
                width: 80
                anchors.verticalCenter: parent.verticalCenter
                text: volume.modelData.name
                color: Theme.muted
                elide: Text.ElideMiddle
                wrapMode: Text.NoWrap
            }
            Rectangle {
                x: 100
                width: parent.width - x - 146
                height: 6
                anchors.verticalCenter: parent.verticalCenter
                color: "transparent"
                border.width: 1
                border.color: Theme.edge
                Rectangle {
                    width: parent.width * volume.modelData.share
                    height: parent.height
                    color: volume.modelData.share > 0.9 ? Theme.tones[5] : Theme.accent
                }
            }
            UText {
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                width: 124
                horizontalAlignment: Text.AlignRight
                text: volume.modelData.now
                font.pixelSize: Theme.small
                wrapMode: Text.NoWrap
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
        model: view.one.disks
        UFact {
            required name
            required value
            required tone
            required property string key
            width: view.width
        }
    }
    GroupHeading {
        visible: view.one.known
        text: qsTr("Computer")
    }
    UText {
        visible: view.one.known && !view.one.described
        x: Theme.pad
        width: parent.width - 2 * x
        text: qsTr("Not reported.")
        color: Theme.muted
    }
    Repeater {
        model: view.one.computer
        UFact {
            required name
            required value
            required property string key
            width: view.width
        }
    }
    GroupHeading {
        visible: view.one.system.count > 0
        text: qsTr("Operating system settings")
    }
    Repeater {
        model: view.one.system
        UFact {
            required name
            required value
            required tone
            required property string key
            objectName: "system-" + key
            width: view.width
        }
    }
    GroupHeading {
        visible: view.one.known
        text: qsTr("Security")
    }
    UText {
        visible: view.one.known && !view.one.secured
        x: Theme.pad
        width: parent.width - 2 * x
        text: qsTr("Not reported.")
        color: Theme.muted
    }
    Repeater {
        model: view.one.security
        UFact {
            required name
            required value
            required property string key
            width: view.width
        }
    }
}
