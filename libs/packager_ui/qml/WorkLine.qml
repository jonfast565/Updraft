import QtQuick
import Updraft.Style

// What it is doing, how far that is, and a way to stop it.
Item {
    id: work
    required property PackagerDesk desk
    implicitHeight: Math.max(said.height, cancel.height)
    onVisibleChanged: {
        if (visible) {
            cancel.forceActiveFocus();
        }
    }
    Column {
        id: said
        anchors {
            left: parent.left
            right: cancel.left
            rightMargin: 12
            verticalCenter: parent.verticalCenter
        }
        spacing: 3
        UText {
            objectName: "step"
            width: parent.width
            text: qsTr("%1…").arg(work.desk.step)
            elide: Text.ElideMiddle
            wrapMode: Text.NoWrap
        }
        UBar {
            objectName: "bar"
            visible: work.desk.progress >= 0
            width: parent.width
            name: work.desk.step
            value: work.desk.progress
        }
        Item {   // nobody can tell how far it is
            objectName: "waiting"
            visible: work.desk.progress < 0
            width: parent.width
            height: 16
            Accessible.role: Accessible.ProgressBar
            Accessible.name: work.desk.step
            Rectangle {
                id: frame
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 8
                color: "transparent"
                border.width: 1
                border.color: Theme.edge
                clip: true
                Rectangle {
                    id: runner
                    y: 2
                    x: 2
                    width: Math.round(frame.width / 4)
                    height: 4
                    color: Theme.accent
                    SequentialAnimation {
                        running: work.visible && work.desk.progress < 0 && Theme.calm > 0   // still when less movement is asked for
                        loops: Animation.Infinite
                        NumberAnimation {
                            target: runner
                            property: "x"
                            from: 2
                            to: frame.width - runner.width - 2
                            duration: 1400
                            easing.type: Easing.InOutQuad
                        }
                        NumberAnimation {
                            target: runner
                            property: "x"
                            from: frame.width - runner.width - 2
                            to: 2
                            duration: 1400
                            easing.type: Easing.InOutQuad
                        }
                    }
                }
            }
        }
    }
    UButton {
        id: cancel
        objectName: "cancel"
        anchors {
            right: parent.right
            verticalCenter: parent.verticalCenter
        }
        text: qsTr("Cancel")
        enabled: work.desk.stoppable
        why: qsTr("It can't be stopped any more")
        onClicked: work.desk.stop()
    }
}
