import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// What can be done with the machine on the screen, within reach the whole time: who controls it comes first.
Item {
    id: tools
    required property DesktopDesk desk
    property bool macros: false
    signal macrosWanted(bool on)
    signal pictureWanted   // the keyboard belongs to the picture again
    visible: desk.live
    height: visible ? Theme.control + 13 : 0
    Row {
        anchors {
            left: parent.left
            leftMargin: Theme.pad
            verticalCenter: parent.verticalCenter
        }
        spacing: 8
        UButton {
            objectName: "control"
            kind: tools.desk.acts ? "plain" : "main"
            glyph: UIcon.Screen
            text: tools.desk.acts ? qsTr("Give back control") : qsTr("Take control")
            enabled: tools.desk.whyNotControl === ""
            why: tools.desk.whyNotControl
            onClicked: tools.desk.toggleControl()
        }
        UButton {
            objectName: "attention"
            visible: tools.desk.attends
            text: qsTr("Ctrl+Alt+Del")
            onClicked: {
                tools.desk.pressAttention();
                tools.pictureWanted();
            }
        }
        Row {
            visible: tools.desk.holdAct !== ""
            spacing: 2
            UButton {
                objectName: "hold"
                glyph: UIcon.Lock
                text: tools.desk.holdAct
                enabled: tools.desk.whyNotHold === ""
                why: tools.desk.whyNotHold
                onClicked: {
                    tools.desk.toggleHold();
                    tools.pictureWanted();
                }
            }
            UInfo {
                about: qsTr("their input")
                article: "terminal-and-screen"
                words: (tools.desk.whyNotHold !== "" ? tools.desk.whyNotHold + " " : "") + qsTr("While you control the machine, its own mouse and keyboard do nothing. Unlock them when the person there has to do something, like typing a password. Pressing Esc three times there always ends the session.")
            }
        }
    }
    Row {
        anchors {
            right: parent.right
            rightMargin: Theme.pad
            verticalCenter: parent.verticalCenter
        }
        spacing: 8
        DeskSound {
            objectName: "machineSound"
            line: tools.desk.machineSound
            onPictureWanted: tools.pictureWanted()
        }
        DeskSound {
            objectName: "roomSound"
            line: tools.desk.roomSound
            onPictureWanted: tools.pictureWanted()
        }
        DeskSound {
            objectName: "voice"
            line: tools.desk.voice
            onPictureWanted: tools.pictureWanted()
        }
        UButton {
            objectName: "macrosTool"
            text: tools.macros ? qsTr("Hide macros") : qsTr("Macros")
            onClicked: tools.macrosWanted(!tools.macros)
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
