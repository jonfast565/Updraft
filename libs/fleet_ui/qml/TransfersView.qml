pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// What machines do with files, one machine or many: each with its operations below it, and a bar for each of them.
Item {
    id: view
    required property TransferBoard board
    property string title: qsTr("Transfers")
    property string nothing: qsTr("Nothing was asked for in the last day.")
    property string chosen
    default property alias actions: upper.data
    UHeader {
        id: upper
        width: parent.width
        implicitHeight: Theme.slim + 6
        text: view.title
        lined: true
        UText {
            objectName: "queueSummary"
            height: overall.height
            verticalAlignment: Text.AlignVCenter
            rightPadding: 8
            text: view.board.summary
            color: Theme.muted
            wrapMode: Text.NoWrap
        }
        UBar {
            id: overall
            objectName: "queueBar"
            visible: view.board.progress >= 0
            width: 180
            value: Math.max(0, view.board.progress)
            name: qsTr("All transfers")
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
            required progress
            objectName: "operation-" + key
            selected: key === view.chosen
            end: by === "" ? "" : qsTr("for %1").arg(by)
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
                spacing: 2
                UBar {
                    objectName: "bar-" + row.key
                    visible: row.progress >= 0
                    anchors.verticalCenter: parent.verticalCenter
                    width: 140
                    value: Math.max(0, row.progress)
                    name: row.text
                }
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
        UText {
            objectName: "queueEmpty"
            visible: view.board.rows.count === 0 && text !== ""
            x: Theme.pad
            y: 4
            text: view.nothing
            color: Theme.muted
        }
    }
}
