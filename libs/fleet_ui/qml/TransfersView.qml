pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// What machines do with files, one machine or many: each with its operations below it, and a bar for each of them.
Item {
    id: view
    required property TransferBoard board
    property string title: qsTr("Transfers")
    property bool page: false     // it is a page of its own
    property string nothing: qsTr("Nothing was asked for in the last day.")
    property string chosen
    default property alias actions: upper.tools
    UHeader {
        id: upper
        visible: text !== ""
        width: parent.width
        implicitHeight: !visible ? 0 : view.page ? Theme.header : Theme.slim + 6
        text: view.title
        lined: true
        UText {
            objectName: "queueSummary"
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            rightPadding: 8
            text: view.board.summary
            color: Theme.muted
            wrapMode: Text.NoWrap
        }
        Item {
            visible: view.board.progress >= 0
            width: 192
            height: Theme.control
            UBar {
                objectName: "queueBar"
                anchors.verticalCenter: parent.verticalCenter
                width: 180
                value: Math.max(0, view.board.progress)
                name: qsTr("All transfers")
            }
        }
    }
    UList {
        id: list
        objectName: "operations"
        anchors {
            top: upper.bottom
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        name: view.title
        model: view.board.rows
        chosen: view.chosen
        focus: false
        Accessible.role: Accessible.Tree
        onPicked: key => view.chosen = key
        Keys.onPressed: event => {
            if (event.text === "+" || event.text === "-") {
                const plus = view.board.isOpen(view.chosen);
                if (view.chosen !== "" && view.chosen.indexOf("/") < 0 && plus === (event.text === "-")) {
                    view.board.toggle(view.chosen);
                }
                event.accepted = true;
            }
        }
        delegate: UListRow {
            id: row
            required property string by
            required property int depth
            required property int sign
            required property bool canPause
            required property bool canResume
            required property bool canRemove
            required property bool here
            required property string whyNot
            required text
            required line
            required tone
            required property real far
            objectName: "operation-" + key
            selected: key === view.chosen
            Accessible.role: Accessible.TreeItem
            Accessible.description: sign === TransferBoard.Plus ? qsTr("closed") : sign === TransferBoard.Minus ? qsTr("open") : ""
            onDoubleClicked: {
                if (sign !== TransferBoard.NoSign) {
                    view.board.toggle(key);
                }
            }
            lead: Row {
                leftPadding: row.depth * 24
                TreeSign {
                    objectName: "sign-" + row.key
                    visible: row.depth === 0
                    shown: row.sign !== TransferBoard.NoSign
                    plus: row.sign === TransferBoard.Plus
                    onToggled: view.board.toggle(row.key)
                }
            }
            tail: Row {
                spacing: 8
                UText {
                    visible: text !== "" && row.width > 560
                    height: parent.height
                    verticalAlignment: Text.AlignVCenter
                    text: row.by === "" ? "" : qsTr("for %1").arg(row.by)
                    font.pixelSize: Theme.small
                    color: Theme.muted
                    wrapMode: Text.NoWrap
                }
                Item {
                    width: row.width > 560 ? 140 : 100
                    height: parent.height
                    UBar {
                        objectName: "bar-" + row.key
                        visible: row.far >= 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        value: Math.max(0, row.far)
                        name: row.text
                    }
                }
                Item {
                    width: 2 * Theme.control
                    height: Theme.control
                    Row {
                        anchors.right: parent.right
                        UIconButton {
                            objectName: "showPlace-" + row.key
                            visible: row.here
                            glyph: UIcon.Folder
                            text: qsTr("Show where it is")
                            onClicked: view.board.ask(row.key, TransferBoard.ShowPlace)
                        }
                        UIconButton {
                            objectName: "pause-" + row.key
                            visible: row.canPause || row.canResume
                            glyph: row.canResume ? UIcon.Resume : UIcon.Pause
                            text: row.canResume ? qsTr("Go on") : qsTr("Pause")
                            enabled: row.whyNot === ""
                            why: row.whyNot
                            onClicked: view.board.ask(row.key, row.canResume ? TransferBoard.Resume : TransferBoard.Pause)
                        }
                        UIconButton {
                            objectName: "remove-" + row.key
                            visible: row.canRemove
                            glyph: UIcon.Cancel
                            text: qsTr("Remove")
                            enabled: row.whyNot === ""
                            why: row.whyNot
                            onClicked: view.board.ask(row.key, TransferBoard.Remove)
                        }
                    }
                }
            }
        }
        UText {
            objectName: "queueEmpty"
            visible: view.board.rows.count === 0 && view.nothing !== ""
            x: Theme.pad
            y: 4
            text: view.nothing
            color: Theme.muted
        }
    }
}
