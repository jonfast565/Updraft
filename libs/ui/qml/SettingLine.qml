pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// A setting: its name, the control that fits it, and who decided what it is. The arrow keys go from one to the next; Enter changes it.
UListRow {
    id: row
    required text
    required property SettingsDesk desk
    required property string value
    required property string from
    required property int control
    required property bool on
    required property var options
    required property int option
    required property bool able
    required property bool changed
    signal opened
    implicitHeight: Theme.slim + 4
    onDoubleClicked: {
        if (control === SettingsDesk.Other) {
            opened();
        }
    }
    Accessible.name: [text, value, from, changed ? qsTr("not saved yet") : ""].filter(s => s !== "").join(", ")
    contentItem: Item {
        Cell {
            x: Theme.pad
            width: parent.width * 0.42 - x
            text: row.text
            font.weight: row.changed ? Font.DemiBold : Font.Normal
        }
        Loader {
            x: parent.width * 0.42 + 8
            width: parent.width * 0.34 - 8
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: row.control === SettingsDesk.Flag ? flag : row.control === SettingsDesk.Choice ? choice : words
        }
        Cell {
            x: parent.width * 0.76 + 8
            width: parent.width * 0.24 - 8 - Theme.pad
            text: row.changed ? qsTr("Not saved") : row.from
            font.pixelSize: Theme.small
            color: row.changed ? Theme.tones[4] : Theme.muted
        }
    }
    component Cell: UText {
        anchors.verticalCenter: parent?.verticalCenter
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
        Accessible.ignored: true
    }
    Component {
        id: words
        UText {
            text: row.value
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
            color: Theme.muted
            Accessible.ignored: true
        }
    }
    Component {
        id: flag
        Item {
            implicitHeight: 24
            USwitch {
                objectName: "switch-" + row.key
                y: 1
                width: 36
                height: 22
                focusPolicy: Qt.NoFocus
                checked: row.on
                enabled: row.able
                Accessible.name: row.text
                onToggled: {
                    row.desk.set(row.key, checked);
                    checked = Qt.binding(() => row.on);
                }
            }
            UText {
                x: 44
                anchors.verticalCenter: parent.verticalCenter
                text: row.on ? qsTr("On") : qsTr("Off")
                color: Theme.muted
                Accessible.ignored: true
            }
        }
    }
    Component {
        id: choice
        USelect {
            objectName: "select-" + row.key
            implicitHeight: 24
            focusPolicy: Qt.NoFocus
            model: row.options
            currentIndex: row.option
            displayText: row.value
            enabled: row.able
            Accessible.name: row.text
            onActivated: index => row.desk.pick(row.key, index)
        }
    }
}
