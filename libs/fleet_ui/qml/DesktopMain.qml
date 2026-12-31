pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// One machine's screen, and the macros for it.
T.ApplicationWindow {
    id: win
    required property DesktopDesk desk
    property bool macros: false
    title: qsTr("%1 - Desktop").arg(desk.machineName)
    width: 1120
    height: 760
    minimumWidth: 800
    minimumHeight: 640
    color: Theme.page
    font.pixelSize: Theme.body
    onClosing: close => close.accepted = sheets.mayClose()
    onVisibilityChanged: desk.watched = visibility !== Window.Minimized && visibility !== Window.Hidden
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    UHelpKey {
        where: "console.desktop"
    }

    Item {
        id: bar
        width: parent.width
        height: Theme.header
        Row {
            anchors {
                left: parent.left
                leftMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            spacing: 14
            USelect {
                objectName: "displays"
                visible: win.desk.live
                width: 220
                model: win.desk.displays
                currentIndex: win.desk.display
                Accessible.name: qsTr("Display")
                onActivated: index => win.desk.select(index)
            }
            UCheck {
                objectName: "actual"
                visible: win.desk.live
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Actual size")
                on: !win.desk.pane.fit
                onClicked: win.desk.pane.fit = !win.desk.pane.fit
            }
            Row {
                visible: win.desk.inSession && win.desk.code !== ""
                spacing: 2
                UText {
                    objectName: "code"
                    height: Theme.control
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Code %1").arg(win.desk.code)
                    font.weight: Font.DemiBold
                    wrapMode: Text.NoWrap
                }
                UInfo {
                    about: qsTr("the code")
                    article: "terminal-and-screen"
                    words: qsTr("The banner on the machine shows the same code. If the person there reads you another one, end the session.")
                }
            }
            UText {
                objectName: "stats"
                visible: text !== ""
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                text: win.desk.stats
                color: Theme.muted
                wrapMode: Text.NoWrap
                Accessible.name: qsTr("Frame rate and round trip: %1").arg(text)
            }
        }
        Row {
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            spacing: 8
            UButton {
                objectName: "attention"
                visible: win.desk.attends
                text: qsTr("Ctrl+Alt+Del")
                onClicked: {
                    win.desk.pressAttention();
                    pad.item.forceActiveFocus(Qt.OtherFocusReason);
                }
            }
            Row {
                visible: win.desk.holdAct !== ""
                spacing: 2
                UButton {
                    objectName: "hold"
                    text: win.desk.holdAct
                    enabled: win.desk.whyNotHold === ""
                    why: win.desk.whyNotHold
                    onClicked: {
                        win.desk.toggleHold();
                        pad.item.forceActiveFocus(Qt.OtherFocusReason);
                    }
                }
                UInfo {
                    about: qsTr("their input")
                    article: "terminal-and-screen"
                    words: (win.desk.whyNotHold !== "" ? win.desk.whyNotHold + " " : "") + qsTr("While you control the machine, its own mouse and keyboard do nothing. Unlock them when the person there has to do something, like typing a password. Pressing Esc three times there always ends the session.")
                }
            }
            UButton {
                objectName: "macros"
                text: win.macros ? qsTr("Hide macros") : qsTr("Macros")
                onClicked: win.macros = !win.macros
            }
            UButton {
                objectName: "end"
                visible: win.desk.inSession
                text: win.desk.live ? qsTr("End…") : qsTr("Cancel")
                Accessible.name: win.desk.live ? qsTr("End the session") : qsTr("Take back the request")
                onClicked: win.desk.askToEnd()
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    SessionStart {
        anchors {
            top: bar.bottom
            bottom: parent.bottom
            left: parent.left
            right: side.left
        }
        visible: !win.desk.inSession
        desk: win.desk
        UChoice {
            objectName: "scope"
            name: qsTr("What to ask for")
            options: [qsTr("See the screen"), qsTr("See and control it")]
            current: win.desk.control ? 1 : 0
            onPicked: index => win.desk.control = index === 1
        }
    }
    Item {
        id: page
        anchors {
            top: bar.bottom
            bottom: parent.bottom
            left: parent.left
            right: side.left
        }
        visible: win.desk.inSession
        SessionVerify {
            id: verify
            width: parent.width
            desk: win.desk
        }
        DeskPad {
            id: pad
            anchors {
                top: verify.bottom
                bottom: foot.top
                left: parent.left
                right: parent.right
            }
            pane: win.desk.pane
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
    MacroPane {
        id: side
        objectName: "macroPane"
        anchors {
            top: bar.bottom
            bottom: parent.bottom
            right: parent.right
        }
        visible: win.macros
        width: visible ? 340 : 0
        desk: win.desk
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
