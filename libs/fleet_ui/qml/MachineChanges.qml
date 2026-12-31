pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What changed on this machine, newest first.
Column {
    id: view
    required property MachineDetail one
    readonly property MachineHistory history: one.history
    Repeater {
        model: view.history.rows
        Item {
            id: change
            required property string key
            required property string name
            required property string text
            required property string time
            width: view.width
            height: words.height + 12
            Accessible.role: Accessible.ListItem
            Accessible.name: [change.name, change.text, change.time].join(", ")
            Column {
                id: words
                x: Theme.pad
                y: 6
                width: parent.width - 2 * x
                Item {
                    width: parent.width
                    height: what.height
                    UText {
                        id: what
                        width: when.x - 10
                        text: change.name
                        font.weight: Font.DemiBold
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    }
                    UText {
                        id: when
                        anchors {
                            right: parent.right
                            baseline: what.baseline
                        }
                        text: change.time
                        font.pixelSize: Theme.small
                        color: Theme.muted
                    }
                }
                USelectable {
                    width: parent.width
                    text: change.text
                    activeFocusOnTab: false
                    wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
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
    UButton {
        objectName: "olderChanges"
        visible: view.history.more
        x: Theme.pad - 8
        kind: "quiet"
        text: qsTr("Show older")
        onClicked: view.history.older()
    }
    UText {
        objectName: "historyNote"
        visible: text !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        text: view.history.note
        color: Theme.muted
    }
}
