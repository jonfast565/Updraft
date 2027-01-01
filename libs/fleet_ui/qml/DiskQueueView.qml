pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// The operations with files that a machine has to do, whoever asked for them, with a bar each.
Item {
    id: view
    required property DiskDesk desk
    readonly property DiskQueue queue: desk.queue
    property string chosen
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    UHeader {
        id: upper
        width: parent.width
        implicitHeight: Theme.slim + 6
        text: qsTr("Operations")
        lined: true
        UText {
            objectName: "queueSummary"
            height: overall.height
            verticalAlignment: Text.AlignVCenter
            rightPadding: 8
            text: view.queue.summary
            color: Theme.muted
            wrapMode: Text.NoWrap
        }
        UBar {
            id: overall
            objectName: "queueBar"
            visible: view.queue.progress >= 0
            width: 180
            value: Math.max(0, view.queue.progress)
            name: qsTr("All operations")
        }
    }
    UList {
        objectName: "operations"
        anchors {
            top: upper.bottom
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        name: qsTr("Operations")
        model: view.queue.rows
        chosen: view.chosen
        focus: false
        onPicked: key => view.chosen = key
        delegate: UListRow {
            id: row
            required property string title
            required property string by
            required property bool canPause
            required property bool canResume
            required property bool canRemove
            required property bool here
            required property string whyNot
            required line
            required tone
            required progress
            objectName: "operation-" + key
            text: title
            selected: key === view.chosen
            end: by === "" ? "" : qsTr("for %1").arg(by)
            tail: Row {
                UIconButton {
                    objectName: "showPlace-" + row.key
                    visible: row.here
                    glyph: UIcon.Folder
                    text: qsTr("Show where it is")
                    onClicked: view.desk.showPlace(row.key)
                }
                UIconButton {
                    objectName: "pause-" + row.key
                    visible: row.canPause || row.canResume
                    glyph: row.canResume ? UIcon.Resume : UIcon.Pause
                    text: row.canResume ? qsTr("Go on") : qsTr("Pause")
                    enabled: row.whyNot === ""
                    why: row.whyNot
                    onClicked: row.canResume ? view.desk.resume(row.key) : view.desk.pause(row.key)
                }
                UIconButton {
                    objectName: "remove-" + row.key
                    visible: row.canRemove
                    glyph: UIcon.Cancel
                    text: qsTr("Remove")
                    enabled: row.whyNot === ""
                    why: row.whyNot
                    onClicked: view.desk.remove(row.key)
                }
            }
        }
        UText {
            objectName: "queueEmpty"
            visible: view.queue.empty
            x: Theme.pad
            y: 4
            text: qsTr("Nothing was asked for in the last day.")
            color: Theme.muted
        }
    }
}
