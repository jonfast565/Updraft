pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Under the script: warnings about it, and what came of running it.
Item {
    id: below
    required property ScriptEditorDesk desk
    UChoice {
        id: choice
        objectName: "editorTabs"
        x: Theme.pad - 8
        name: qsTr("Show")
        options: below.desk.tabs
        current: below.desk.tab
        onPicked: index => below.desk.tab = index
    }
    Row {
        visible: below.desk.tab === ScriptEditorDesk.Live && below.desk.ran
        anchors {
            right: parent.right
            rightMargin: Theme.pad
        }
        spacing: 8
        UButton {
            objectName: "stop"
            text: qsTr("Stop…")
            Accessible.name: qsTr("Stop the script on the chosen machine")
            enabled: below.desk.whyNotStop === ""
            why: below.desk.whyNotStop
            onClicked: below.desk.stop()
        }
        UButton {
            objectName: "stopAll"
            text: qsTr("Stop everywhere…")
            enabled: below.desk.whyNotStopAll === ""
            why: below.desk.whyNotStopAll
            onClicked: below.desk.stopAll()
        }
    }
    Item {
        anchors {
            left: parent.left
            right: parent.right
            top: choice.bottom
            topMargin: 4
            bottom: parent.bottom
        }
        UList {
            id: list
            objectName: "warnings"
            anchors.fill: parent
            visible: below.desk.tab === ScriptEditorDesk.Warnings
            name: qsTr("Warnings about this script")
            model: below.desk.warnings
            onPicked: key => {
                chosen = key;
                below.desk.goToWarning(key);
            }
            delegate: UListRow {
                id: warning
                required text
                required end
                objectName: "warning" + key
                selected: key === (ListView.view as UList)?.chosen
                lead: UIcon {
                    width: 16
                    height: 16
                    name: UIcon.Alert
                    color: Theme.tones[4]
                }
                UTip {
                    shown: warning.hovered
                    text: warning.text
                }   // a long one is cut off in a narrow window
            }
        }
        UText {
            objectName: "noWarnings"
            visible: list.visible && list.count === 0
            x: Theme.pad
            y: 6
            text: qsTr("No warnings.")
            color: Theme.muted
        }
        CommandResults {
            anchors.fill: parent
            visible: below.desk.tab === ScriptEditorDesk.Live && below.desk.ran
            results: below.desk.live
        }
        ResultsBody {
            anchors.fill: parent
            visible: below.desk.tab === ScriptEditorDesk.Results && below.desk.ran
            board: below.desk.board
            within: true
        }
        UEmpty {
            objectName: "notRun"
            anchors.fill: parent
            visible: below.desk.tab !== ScriptEditorDesk.Warnings && !below.desk.ran
            glyph: UIcon.Play
            title: qsTr("Nothing has run from this editor yet")
        }
    }
}
