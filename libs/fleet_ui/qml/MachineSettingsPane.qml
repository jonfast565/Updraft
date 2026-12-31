pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Every setting for whom was chosen: what it is there, and changing it.
Item {
    id: pane
    required property MachineSettingsDesk desk
    function find(): void {
        seek.forceActiveFocus(Qt.ShortcutFocusReason);
        seek.selectAll();
    }
    Column {
        id: head
        visible: list.visible
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        bottomPadding: 6
        spacing: 8
        UText {
            objectName: "placeName"
            width: parent.width
            text: pane.desk.name
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Flow {
            width: parent.width
            spacing: 10
            UText {
                objectName: "reach"
                visible: text !== ""
                height: 18
                verticalAlignment: Text.AlignVCenter
                text: pane.desk.reach
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            UBadge {
                objectName: "settingsStanding"
                visible: text !== ""
                text: pane.desk.standing
                tone: pane.desk.standingTone
            }
        }
        Flow {
            width: parent.width
            spacing: 8
            UButton {
                objectName: "changeSetting"
                kind: "main"
                text: qsTr("Change…")
                enabled: pane.desk.whyNotChange === ""
                why: pane.desk.whyNotChange
                onClicked: pane.desk.change()
            }
            UButton {
                objectName: "clearSetting"
                text: qsTr("Clear…")
                enabled: pane.desk.whyNotClear === ""
                why: pane.desk.whyNotClear
                onClicked: pane.desk.clear()
            }
            UButton {
                objectName: "groupUp"
                visible: pane.desk.ordered
                kind: "quiet"
                text: qsTr("Move up")
                enabled: pane.desk.canUp
                onClicked: pane.desk.move(-1)
            }
            UButton {
                objectName: "groupDown"
                visible: pane.desk.ordered
                kind: "quiet"
                text: qsTr("Move down")
                enabled: pane.desk.canDown
                onClicked: pane.desk.move(1)
            }
            UInfo {
                visible: pane.desk.ordered
                about: qsTr("the order")
                words: qsTr("When two groups set the same setting for a machine, the lower one counts.")
            }
        }
        UText {
            objectName: "whyNotChange"
            width: parent.width
            visible: text !== ""
            text: pane.desk.whyNotChange !== "" ? pane.desk.whyNotChange : pane.desk.whyNotClear
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        Column {
            objectName: "stands"
            width: parent.width
            visible: stand.count > 0
            spacing: 2
            Repeater {
                id: stand
                model: pane.desk.stands
                Row {
                    id: one
                    required property string key
                    required property string text
                    required property string line
                    required property int tone
                    required property string machine
                    width: parent?.width ?? 0
                    spacing: 8
                    UButton {
                        id: go
                        objectName: "standsAt-" + one.key
                        visible: one.machine !== ""
                        kind: "quiet"
                        text: one.text
                        onClicked: pane.desk.place = "machine:" + one.machine
                    }
                    UText {
                        id: what
                        visible: !go.visible
                        text: one.text
                        font.pixelSize: Theme.small
                    }
                    UText {
                        objectName: "stand-" + one.key
                        width: parent.width - x
                        anchors.verticalCenter: parent.verticalCenter
                        text: one.line
                        color: Theme.tones[one.tone]
                        font.pixelSize: Theme.small
                    }
                }
            }
        }
        ToneNote {
            objectName: "settingsNote"
            width: parent.width
            text: pane.desk.note
            tone: 4
        }
        Row {
            width: parent.width
            spacing: 8
            UField {
                id: seek
                objectName: "settingSearch"
                width: parent.width - only.width - 8
                placeholderText: qsTr("Search settings")
                text: pane.desk.search
                Accessible.name: qsTr("Search settings")
                onTextEdited: pane.desk.search = text
                Keys.onEscapePressed: pane.desk.search = ""
                Keys.onDownPressed: list.forceActiveFocus(Qt.TabFocusReason)
            }
            UCheck {
                id: only
                objectName: "onlySet"
                width: implicitWidth
                text: qsTr("Only set")
                on: pane.desk.onlySet
                onClicked: pane.desk.onlySet = !pane.desk.onlySet
            }
        }
    }
    Rectangle {
        visible: list.visible
        anchors.top: head.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    UList {
        id: list
        objectName: "settings"
        anchors {
            left: parent.left
            right: parent.right
            top: head.bottom
            topMargin: 1
            bottom: parent.bottom
        }
        visible: pane.desk.state === MachineSettingsDesk.Shown
        name: qsTr("Settings")
        model: pane.desk.settings
        chosen: pane.desk.chosen
        onPicked: key => pane.desk.chosen = key
        Keys.onReturnPressed: pane.desk.change()
        Keys.onEnterPressed: pane.desk.change()
        section.property: "group"
        section.delegate: GroupHeading {
            required property string section
            text: section
        }
        delegate: SettingRow {
            objectName: "setting-" + key
            selected: key === (ListView.view as UList)?.chosen
            onOpened: pane.desk.change()
        }
    }
    UText {
        objectName: "noSetting"
        x: Theme.pad
        anchors.top: list.top
        topPadding: 12
        visible: list.visible && list.count === 0
        text: pane.desk.search !== "" ? qsTr("No setting fits.") : qsTr("Nothing is set here.")
        color: Theme.muted
    }
    UEmpty {
        objectName: "noSettings"
        anchors.fill: parent
        visible: !list.visible
        glyph: pane.desk.state === MachineSettingsDesk.Failed ? UIcon.Alert : UIcon.Settings
        title: pane.desk.title
        text: pane.desk.words
        action: pane.desk.state === MachineSettingsDesk.Failed ? qsTr("Try again") : ""
        onTriggered: pane.desk.retry()
    }
}
