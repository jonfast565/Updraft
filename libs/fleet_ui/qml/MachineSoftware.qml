pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// What is installed, the recent installs, and the log of the one that is chosen.
Column {
    id: view
    required property MachineDetail one
    readonly property MachineInstalls installs: one.installs
    GroupHeading {
        text: qsTr("Installed")
    }
    UText {
        visible: view.one.software.count === 0
        x: Theme.pad
        text: view.one.known ? qsTr("Nothing of ours.") : qsTr("Loading")
        color: Theme.muted
    }
    Repeater {
        model: view.one.software
        UFact {
            required name
            required property string version
            required property string key
            value: version
            width: view.width
        }
    }
    GroupHeading {
        text: qsTr("Recent installs")
    }
    UText {
        visible: view.installs.rows.count === 0
        x: Theme.pad
        width: parent.width - 2 * x
        text: view.installs.known ? qsTr("None reported.") : qsTr("Loading")
        color: Theme.muted
    }
    Repeater {
        model: view.installs.rows
        UListRow {
            required property string title
            required property string time
            required line
            required tone
            objectName: "install-" + key
            width: view.width
            focusPolicy: Qt.TabFocus
            text: title
            end: time
            selected: key === view.installs.chosen
            ring: visualFocus
            onClicked: view.installs.chosen = key
            Keys.onReturnPressed: view.installs.chosen = key
        }
    }
    UText {
        visible: text !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 4
        text: view.installs.kept
        font.pixelSize: Theme.small
        color: Theme.muted
    }
    GroupHeading {
        visible: view.installs.chosen !== ""
        text: qsTr("Log")
    }
    UText {
        visible: text !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        bottomPadding: 4
        text: view.installs.note
        font.pixelSize: Theme.small
        color: Theme.muted
    }
    Rectangle {
        visible: view.installs.chosen !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        height: log.height + 12
        color: Theme.ground
        border.width: 1
        border.color: Theme.line
        USelectable {
            id: log
            objectName: "installLog"
            x: 8
            y: 6
            width: parent.width - 16
            font.family: Theme.mono
            font.pixelSize: Theme.small
            wrapMode: TextEdit.WrapAnywhere
            Accessible.name: qsTr("Log of the install")
        }
        UText {
            visible: view.installs.log.length === 0 && view.installs.note === ""
            x: 8
            y: 6
            text: qsTr("Nothing yet.")
            font.pixelSize: Theme.small
            color: Theme.muted
        }
        OutputDocument {
            area: log
            chunks: view.installs.log
            colors: Theme.terminal
        }
    }
}
