pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Packager
import Updraft.Style
import Updraft.Fleet.Sessions

// Who asks for a session, for how long, and with which key.
Flickable {
    id: page
    required property SessionDesk desk
    default property alias extra: slot.data   // what only one kind of session asks
    contentHeight: all.height + 32
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    T.ScrollBar.vertical: UScroll {}
    component Minutes: FormField {
        id: box
        required property string name
        required property string now
        signal typed(string text)
        UField {
            objectName: box.name
            width: parent.width
            text: box.now
            wrong: box.problem !== ""
            inputMethodHints: Qt.ImhDigitsOnly
            Accessible.name: box.label
            onTextEdited: box.typed(text)
        }
    }
    Column {
        id: all
        x: Math.max(16, (page.width - width) / 2)
        y: 16
        width: Math.min(440, page.width - 32)
        spacing: 12
        Column {
            width: parent.width
            spacing: 2
            Item {
                width: parent.width
                height: Math.max(heading.height, info.height)
                UText {
                    id: heading
                    width: parent.width - info.width - 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Connect to %1").arg(page.desk.machineName)
                    font.pixelSize: Theme.title
                    font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                UInfo {
                    id: info
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    about: qsTr("this session")
                    article: "terminal-and-screen"
                    words: page.desk.more
                }
            }
            UText {
                width: parent.width
                visible: text !== ""
                text: page.desk.about
                color: Theme.muted
            }
        }
        Item {
            visible: page.desk.problem !== ""
            width: parent.width
            height: said.height
            UIcon {
                y: 1
                width: 16
                height: 16
                name: UIcon.Alert
                color: Theme.tones[5]
            }
            Column {
                id: said
                x: 24
                width: parent.width - x
                spacing: 8
                UText {
                    objectName: "problemText"
                    width: parent.width
                    text: page.desk.problem
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }
        }
        Column {
            id: slot
            width: parent.width
            spacing: 12
            visible: children.length > 0
        }
        Row {
            width: parent.width
            spacing: 12
            Minutes {
                width: (parent.width - 12) / 2
                name: "minutes"
                label: qsTr("Session length, minutes")
                now: page.desk.minutes
                problem: page.desk.minutesProblem
                hint: page.desk.minutesHint
                onTyped: text => page.desk.minutes = text
            }
            Minutes {
                width: (parent.width - 12) / 2
                name: "wait"
                label: qsTr("Request valid for, minutes")
                now: page.desk.wait
                problem: page.desk.waitProblem
                onTyped: text => page.desk.wait = text
            }
        }
        KeyEntry {
            width: parent.width
            model: page.desk.key
        }
        Item {
            width: parent.width
            height: go.height
            UButton {
                id: go
                objectName: "start"
                anchors.right: parent.right
                kind: "main"
                text: page.desk.verb
                enabled: page.desk.whyNot === ""
                why: page.desk.whyNot
                onClicked: page.desk.start()
            }
            UText {
                objectName: "whyNotStart"
                anchors {
                    right: go.left
                    rightMargin: 12
                    left: parent.left
                    verticalCenter: go.verticalCenter
                }
                visible: text !== ""
                text: page.desk.whyNot
                horizontalAlignment: Text.AlignRight
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
    }
}
