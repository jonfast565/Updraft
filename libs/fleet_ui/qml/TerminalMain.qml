pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// A shell on one machine.
T.ApplicationWindow {
    id: win
    required property TerminalDesk desk
    title: desk.title
    width: 920
    height: 600
    minimumWidth: 640
    minimumHeight: 420
    color: Theme.page
    font.pixelSize: Theme.body
    onClosing: close => close.accepted = sheets.mayClose()
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    UHelpKey {
        where: "console.terminal"
    }

    SessionStart {
        anchors.fill: parent
        visible: !win.desk.inSession
        desk: win.desk
    }
    Item {
        id: page
        anchors.fill: parent
        visible: win.desk.inSession
        Item {
            id: bar
            width: parent.width
            height: Theme.header
            UText {
                objectName: "who"
                anchors {
                    left: parent.left
                    leftMargin: Theme.pad
                    right: tools.left
                    rightMargin: 12
                    verticalCenter: parent.verticalCenter
                }
                text: win.desk.who !== "" ? win.desk.who : win.desk.machineName
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
            }
            Row {
                id: tools
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                spacing: 8
                UText {
                    objectName: "stats"
                    visible: text !== ""
                    height: Theme.control
                    verticalAlignment: Text.AlignVCenter
                    rightPadding: 8
                    text: win.desk.stats
                    color: Theme.muted
                    wrapMode: Text.NoWrap
                    Accessible.name: qsTr("Time left and round trip: %1").arg(text)
                }
                UButton {
                    objectName: "copy"
                    visible: win.desk.mayCopy
                    focusPolicy: Qt.NoFocus
                    text: qsTr("Copy")
                    Accessible.description: win.desk.copyKeys
                    onClicked: win.desk.copy()
                    HoverHandler {
                        id: overCopy
                    }
                    UTip {
                        shown: overCopy.hovered
                        text: win.desk.copyKeys
                    }
                }
                UButton {
                    objectName: "paste"
                    visible: win.desk.live
                    focusPolicy: Qt.NoFocus
                    text: qsTr("Paste")
                    Accessible.description: win.desk.pasteKeys
                    onClicked: win.desk.paste()
                    HoverHandler {
                        id: overPaste
                    }
                    UTip {
                        shown: overPaste.hovered && !pasting.visible
                        text: win.desk.pasteKeys
                    }
                }
                UButton {
                    objectName: "end"
                    visible: win.desk.mayEnd
                    focusPolicy: Qt.NoFocus
                    text: win.desk.live ? qsTr("End…") : qsTr("Cancel")
                    Accessible.name: win.desk.live ? qsTr("End the terminal") : qsTr("Take back the request")
                    onClicked: win.desk.askToEnd()
                }
                UButton {
                    objectName: "again"
                    visible: win.desk.mayAsk
                    kind: "main"
                    text: qsTr("New terminal…")
                    onClicked: win.desk.again()
                }
            }
        }
        SessionVerify {
            id: verify
            anchors.top: bar.bottom
            width: parent.width
            desk: win.desk
        }
        Rectangle {
            id: pasting
            objectName: "pasteBar"
            anchors.top: verify.bottom
            width: parent.width
            visible: win.desk.pasteQuestion !== ""
            height: visible ? Math.max(asked.height, choices.height) + 16 : 0
            color: Theme.tints[4]
            onVisibleChanged: {
                if (visible) {
                    Qt.callLater(() => no.forceActiveFocus(Qt.TabFocusReason));
                }
            }
            UText {
                id: asked
                objectName: "pasteQuestion"
                anchors {
                    left: parent.left
                    leftMargin: Theme.pad
                    right: choices.left
                    rightMargin: 16
                    verticalCenter: parent.verticalCenter
                }
                text: win.desk.pasteQuestion
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            Row {
                id: choices
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                spacing: 8
                UButton {
                    id: no
                    objectName: "pasteCancel"
                    text: qsTr("Cancel")
                    Accessible.name: qsTr("Do not paste")
                    Keys.onEscapePressed: win.desk.answerPaste(false)
                    onClicked: win.desk.answerPaste(false)
                }
                UButton {
                    objectName: "pasteAnyway"
                    text: qsTr("Paste")
                    Accessible.name: qsTr("Paste all lines")
                    onClicked: win.desk.answerPaste(true)
                }
            }
        }
        Item {
            id: ended
            anchors.top: pasting.bottom
            width: parent.width
            visible: win.desk.note !== ""
            height: visible ? noted.height + 14 : 0
            UIcon {
                x: Theme.pad
                width: 16
                height: 16
                anchors.verticalCenter: parent.verticalCenter
                name: win.desk.endedWell ? UIcon.Check : UIcon.Info
                color: Theme.tones[win.desk.endedWell ? 1 : 4]
            }
            UText {
                id: noted
                objectName: "note"
                x: Theme.pad + 24
                width: parent.width - x - Theme.pad
                anchors.verticalCenter: parent.verticalCenter
                text: win.desk.note
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
        TerminalPad {
            id: pad
            anchors {
                top: ended.bottom
                bottom: foot.top
                left: parent.left
                right: parent.right
            }
            pane: win.desk.pane
            focus: true
            item.onCapturingChanged: win.desk.capturing = item.capturing
        }
        UText {
            id: foot
            objectName: "hint"
            x: Theme.pad
            width: parent.width - 2 * x
            anchors.bottom: parent.bottom
            topPadding: 5
            bottomPadding: 6
            text: win.desk.hint
            color: Theme.muted
            font.pixelSize: Theme.small
        }
    }
    Connections {
        target: win.desk
        function onKeyboardWanted(): void {
            pad.item.forceActiveFocus(Qt.OtherFocusReason);
        }
    }
    SessionSheets {
        id: sheets
        desk: win.desk
        onCloseWanted: win.close()
    }
    UWaiting {
        objectName: "working"
        z: 2
        width: parent.width
        on: win.desk.waiting || Activity.on
        name: qsTr("Working")
    }
}
