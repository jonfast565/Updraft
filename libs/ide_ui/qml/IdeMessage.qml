import QtQuick
import Updraft.Style

// How it went, or how far a build is.
Item {
    id: strip
    required property IdeDesk desk
    visible: desk.building || desk.message !== ""
    height: desk.building ? 40 : words.implicitHeight
    UBanner {
        id: words
        visible: !strip.desk.building && text !== ""
        width: parent.width
        text: strip.desk.message
        tone: strip.desk.messageTone
        action: strip.desk.canShow ? qsTr("Show in folder") : ""
        onTriggered: strip.desk.show()
        onDismissed: strip.desk.dismiss()
    }
    Item {
        id: work
        visible: strip.desk.building
        anchors {
            fill: parent
            leftMargin: Theme.pad
            rightMargin: Theme.pad
        }
        onVisibleChanged: {
            if (visible) {
                halt.forceActiveFocus();
            }
        }
        UText {
            id: doing
            objectName: "building"
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Building…")
        }
        UBar {
            objectName: "bar"
            visible: strip.desk.progress >= 0
            anchors {
                left: doing.right
                leftMargin: 12
                right: halt.left
                rightMargin: 12
                verticalCenter: parent.verticalCenter
            }
            name: qsTr("Building")
            value: strip.desk.progress
        }
        UButton {
            id: halt
            objectName: "stop"
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("Stop")
            enabled: strip.desk.stoppable
            why: qsTr("It can't be stopped any more")
            onClicked: strip.desk.stop()
        }
        Rectangle {
            anchors {
                bottom: parent.bottom
                left: parent.left
                right: parent.right
                leftMargin: -Theme.pad
                rightMargin: -Theme.pad
            }
            height: 1
            color: Theme.line
        }
    }
}
