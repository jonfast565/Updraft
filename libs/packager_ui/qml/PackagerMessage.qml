import QtQuick
import Updraft.Style

// How it went, with what can be done about it.
Rectangle {
    id: strip
    required property PackagerDesk desk
    visible: desk.message !== ""
    height: Math.max(words.height, 28) + 8
    color: Theme.tints[desk.messageTone]
    border {
        width: 1
        color: Theme.tones[desk.messageTone]
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: desk.message
    UIcon {
        id: mark
        x: Theme.pad
        anchors.verticalCenter: parent.verticalCenter
        name: strip.desk.messageTone === 3 ? UIcon.Check : strip.desk.messageTone >= 4 ? UIcon.Alert : UIcon.Info
        color: Theme.tones[strip.desk.messageTone]
    }
    USelectable {
        id: words
        objectName: "messageText"
        anchors {
            left: mark.right
            right: actions.left
            margins: 8
            verticalCenter: parent.verticalCenter
        }
        text: strip.desk.message
    }
    Row {
        id: actions
        anchors {
            right: parent.right
            rightMargin: 6
            verticalCenter: parent.verticalCenter
        }
        UButton {
            objectName: "show"
            visible: strip.desk.canShow
            kind: "quiet"
            text: qsTr("Show")
            Accessible.name: qsTr("Show what was made")
            onClicked: strip.desk.show()
        }
        UButton {
            objectName: "rollOut"
            visible: strip.desk.canRollOut
            kind: "quiet"
            text: qsTr("Start rollout…")
            onClicked: strip.desk.rollOut()
        }
        UIconButton {
            objectName: "dismiss"
            text: qsTr("Dismiss")
            glyph: UIcon.Cancel
            onClicked: strip.desk.dismiss()
        }
    }
}
