import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// Nobody has checked yet that this is the machine: what to compare, and the two answers.
Rectangle {
    id: bar
    required property SessionDesk desk
    objectName: "verify"
    visible: desk.verifying
    implicitHeight: visible ? body.height + 20 : 0
    color: Theme.tints[4]
    Item {
        id: body
        x: Theme.pad
        y: 10
        width: parent.width - 2 * x
        height: Math.max(words.height, answers.height)
        UIcon {
            id: mark
            width: 16
            height: 16
            y: 1
            name: UIcon.Alert
            color: Theme.tones[4]
        }
        UText {
            id: words
            objectName: "verifyText"
            anchors {
                left: mark.right
                leftMargin: 8
                right: answers.left
                rightMargin: 16
            }
            text: bar.desk.verifyText
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        Row {
            id: answers
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            spacing: 8
            UButton {
                objectName: "differ"
                text: qsTr("It differs: end")
                onClicked: bar.desk.compared(false)
            }
            UButton {
                objectName: "match"
                text: qsTr("It matches")
                onClicked: bar.desk.compared(true)
            }
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
