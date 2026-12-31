pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Who asked for help. It takes no room while nobody did.
Item {
    id: list
    required property HelpBoard board
    property real most: 200
    visible: board.shown
    height: visible ? body.y + body.height : 0
    GroupHeading {
        id: head
        text: list.board.title
    }
    Rectangle {
        z: 1
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    Column {
        id: body
        anchors.top: head.bottom
        width: parent.width
        bottomPadding: asked.visible ? 0 : 7
        ToneNote {
            objectName: "helpNote"
            x: Theme.pad
            width: parent.width - 2 * x
            text: list.board.note
            tone: 5
        }
        UList {
            id: asked
            objectName: "helpRequests"
            visible: count > 0
            bottomMargin: 0
            width: parent.width
            height: Math.min(contentHeight, Math.max(Theme.row * 2, list.most))
            name: qsTr("Help requests")
            model: list.board.rows
            onPicked: key => {
                chosen = key;
                if (!keyed) {
                    list.board.open(key);
                }
            }
            Keys.onReturnPressed: {
                if (chosen !== "") {
                    list.board.open(chosen);
                }
            }
            delegate: UListRow {
                id: row
                required text
                required line
                required tone
                required property bool fresh
                objectName: "help-" + key
                selected: key === (ListView.view as UList)?.chosen && ring
                lead: UIcon {
                    width: 16
                    height: 16
                    name: UIcon.Person
                    color: Theme.tones[row.tone]
                }
                tail: UButton {
                    objectName: "take-" + row.key
                    visible: row.fresh
                    kind: "quiet"
                    text: qsTr("Take")
                    Accessible.name: qsTr("Take. %1").arg(row.text)
                    enabled: list.board.whyNot === ""
                    why: list.board.whyNot
                    onClicked: list.board.take(row.key)
                }
            }
        }
    }
    USheet {
        id: sheet
        objectName: "helpSheet"
        width: Math.min(520, (T.Overlay.overlay?.width ?? 560) - 40)
        title: list.board.heading
        words: list.board.since
        bare: true
        first: answer
        Connections {
            target: list.board
            function onOpened(): void {
                sheet.open();
            }
            function onGone(): void {
                sheet.close();
            }
            function onAnswerWanted(): void {
                sheet.close();
            }
            function onAllowed(): void {
                sheet.close();
            }
            function onMachineWanted(): void {
                sheet.close();
            }
        }
        Flickable {
            id: box
            width: parent.width
            height: Math.min(260, said.height)
            contentHeight: said.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: UScroll {}
            Column {
                id: said
                width: box.width - 10
                spacing: 4
                USelectable {
                    objectName: "helpWords"
                    width: parent.width
                    text: list.board.words
                    Accessible.name: qsTr("What was written")
                }
                UText {
                    visible: list.board.problems.length > 0
                    topPadding: 6
                    text: qsTr("Updraft's last problems there")
                    font.weight: Font.DemiBold
                }
                Repeater {
                    model: list.board.problems
                    UText {
                        required property string modelData
                        width: said.width
                        text: modelData
                        font.pixelSize: Theme.small
                        color: Theme.muted
                    }
                }
            }
        }
        UText {
            objectName: "helpWhyNot"
            width: parent.width
            visible: text !== ""
            text: list.board.forRights && list.board.whyNotAllow !== "" ? list.board.whyNotAllow : list.board.whyNotAnswer
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        Item {
            width: parent.width
            height: buttons.height + 4
            UButton {
                objectName: "helpMachine"
                x: -7
                kind: "quiet"
                text: qsTr("Show the machine")
                onClicked: list.board.showMachine()
            }
            Row {
                id: buttons
                anchors {
                    right: parent.right
                    bottom: parent.bottom
                }
                spacing: 8
                UButton {
                    objectName: "helpTake"
                    visible: list.board.fresh
                    text: qsTr("Take")
                    enabled: list.board.whyNot === ""
                    why: list.board.whyNot
                    onClicked: list.board.take("")
                }
                UButton {
                    objectName: "helpClose"
                    text: qsTr("Close request")
                    enabled: list.board.whyNot === ""
                    why: list.board.whyNot
                    onClicked: list.board.close()
                }
                UButton {
                    id: answer
                    objectName: "helpAnswer"
                    kind: list.board.forRights ? "" : "main"
                    text: qsTr("Answer…")
                    enabled: list.board.whyNotAnswer === ""
                    why: list.board.whyNotAnswer
                    onClicked: list.board.answer()
                }
                UButton {
                    objectName: "helpAllow"
                    visible: list.board.forRights
                    kind: "main"
                    text: qsTr("Allow…")
                    enabled: list.board.whyNotAllow === ""
                    why: list.board.whyNotAllow
                    onClicked: list.board.allow()
                }
            }
        }
    }
}
