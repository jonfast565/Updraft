pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

Flickable {
    id: view
    required property AgentDesk desk
    signal colorsAsked
    Binding {
        target: view.desk.health
        property: "shown"
        value: view.visible
    }
    Binding {
        target: view.desk.scripts
        property: "shown"
        value: view.visible
    }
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
            UText {
                x: Theme.pad
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("This computer")
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Row {
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                spacing: 6
                UButton {
                    objectName: "helpAsk"
                    visible: view.desk.help.offered
                    text: qsTr("Ask for help…")
                    enabled: view.desk.help.whyNot === ""
                    why: view.desk.help.whyNot
                    onClicked: view.desk.help.begin()
                }
                UButton {
                    objectName: "colorsOpen"
                    text: qsTr("Colors…")
                    onClicked: view.colorsAsked()
                }
            }
        }
        Column {
            id: rights
            readonly property RightsDesk desk: view.desk.rights
            visible: desk.shown
            width: parent.width
            GroupHeading {
                text: qsTr("Administrator rights")
            }
            UText {
                objectName: "rightsLine"
                x: Theme.pad
                width: parent.width - 2 * x
                topPadding: 6
                text: rights.desk.line
                color: rights.desk.tone > 1 ? Theme.tones[rights.desk.tone] : Theme.ink
                font.weight: rights.desk.running ? Font.DemiBold : Font.Normal
            }
            UText {
                objectName: "rightsProblem"
                x: Theme.pad
                width: parent.width - 2 * x
                visible: text !== ""
                text: rights.desk.refused
                color: Theme.tones[5]
                font.pixelSize: Theme.small
            }
            Row {
                x: Theme.pad
                topPadding: 8
                bottomPadding: 10
                spacing: 6
                UButton {
                    objectName: "rightsEnd"
                    visible: rights.desk.running
                    text: qsTr("End now")
                    onClicked: rights.desk.end()
                }
                UButton {
                    objectName: "rightsBecome"
                    visible: rights.desk.canBecome
                    text: qsTr("Become administrator…")
                    onClicked: rights.desk.beginBecome()
                }
                UButton {
                    objectName: "rightsAsk"
                    visible: rights.desk.canAsk
                    text: rights.desk.canBecome ? qsTr("Ask for longer…") : qsTr("Ask for administrator rights…")
                    onClicked: rights.desk.beginAsk()
                }
            }
        }
        HealthView {
            width: parent.width
            visible: view.desk.health.offered
            health: view.desk.health
        }
        GroupHeading {
            visible: asked.count > 0
            text: qsTr("Your requests for help")
        }
        Repeater {
            id: asked
            model: view.desk.help.requests
            Item {
                id: request
                required property var modelData
                width: column.width
                height: said.height + 13
                Accessible.role: Accessible.StaticText
                Accessible.name: modelData.title + ". " + modelData.line
                Column {
                    id: said
                    x: Theme.pad
                    y: 6
                    width: parent.width - 2 * x
                    UText {
                        width: parent.width
                        text: request.modelData.title
                        font.weight: Font.DemiBold
                        Accessible.ignored: true
                    }
                    UText {
                        width: parent.width
                        visible: text !== ""
                        text: request.modelData.note
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        Accessible.ignored: true
                    }
                    UText {
                        width: parent.width
                        text: request.modelData.line
                        color: request.modelData.tone > 1 ? Theme.tones[request.modelData.tone] : Theme.muted
                        font.pixelSize: Theme.small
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
        }
        GroupHeading {
            visible: (view.desk.health.offered || asked.count > 0) && facts.count > 0
            text: qsTr("About")
        }
        UText {
            x: Theme.pad
            visible: facts.count === 0 && !view.desk.health.offered
            text: view.desk.off
            color: Theme.muted
        }
        Repeater {
            id: facts
            model: view.desk.facts
            UFact {
                required property var modelData
                width: column.width
                name: modelData.label
                value: modelData.value
            }
        }
        GroupHeading {
            objectName: "schedules"
            visible: view.desk.scripts.rows.count > 0
            text: qsTr("Scheduled scripts")
        }
        Repeater {
            model: view.desk.scripts.rows
            UFact {
                required name
                required property string next
                objectName: "scheduled"
                width: column.width
                value: next
            }
        }
        GroupHeading {
            text: qsTr("Notifications")
        }
        USwitch {
            objectName: "mute"
            x: Theme.pad
            width: parent.width - 2 * Theme.pad
            text: qsTr("Mute all")
            checked: view.desk.muted
            onToggled: view.desk.muted = checked
        }
        Repeater {
            model: view.desk.notifications
            Column {
                id: kind
                required property var modelData
                width: column.width
                topPadding: 4
                spacing: 4
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                USwitch {
                    objectName: "notify:" + kind.modelData.id
                    x: Theme.pad
                    width: parent.width - 2 * Theme.pad
                    text: kind.modelData.title
                    info: kind.modelData.hint
                    enabled: !view.desk.muted
                    checked: kind.modelData.on
                    onToggled: view.desk.setNotification(kind.modelData.id, checked)
                }
            }
        }
    }
}
