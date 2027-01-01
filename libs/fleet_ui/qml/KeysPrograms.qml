pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// Access keys of programs, and the programs that signed somebody in.
Column {
    id: page
    required property AccessKeysDesk desk
    Repeater {
        model: page.desk.rows
        Item {
            id: row
            required property string key
            required property string text
            required property string line
            required property int tone
            required property bool connected
            objectName: "accessKey-" + key
            width: page.width
            height: said.height + 13
            Accessible.role: Accessible.ListItem
            Accessible.name: text + ", " + line
            Column {
                id: said
                x: Theme.pad
                y: 6
                width: parent.width - 2 * x - over.width - 8
                UText {
                    width: parent.width
                    text: row.text
                    font.weight: Font.Medium
                    Accessible.ignored: true
                }
                UText {
                    width: parent.width
                    text: row.line
                    color: row.tone <= 1 ? Theme.muted : Theme.tones[row.tone]
                    font.pixelSize: Theme.small
                    Accessible.ignored: true
                }
            }
            UButton {
                id: over
                objectName: "endKey-" + row.key
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                text: row.connected ? qsTr("Disconnect…") : qsTr("Revoke…")
                Accessible.name: (row.connected ? qsTr("Disconnect %1") : qsTr("Revoke the access key %1")).arg(row.text)
                onClicked: page.desk.end(row.key)
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 12
        spacing: 8
        UText {
            objectName: "keysState"
            visible: text !== ""
            width: parent.width
            color: Theme.muted
            text: page.desk.state === AccessKeysDesk.Loading ? qsTr("Loading") : page.desk.state === AccessKeysDesk.Empty ? qsTr("There are none yet.") : ""
        }
        ToneNote {
            objectName: "keysNote"
            width: parent.width
            text: page.desk.note
            tone: 4
        }
        ToneNote {
            objectName: "keysProblem"
            width: parent.width
            text: page.desk.problem
            tone: 5
        }
        UButton {
            objectName: "keysAgain"
            visible: page.desk.state === AccessKeysDesk.Failed
            kind: "quiet"
            text: qsTr("Try again")
            Accessible.name: qsTr("Load the access keys again")
            onClicked: page.desk.load()
        }
        Row {
            spacing: 4
            UButton {
                objectName: "newAccessKey"
                kind: "main"
                text: qsTr("New access key…")
                enabled: why === ""
                why: page.desk.whyNotMake
                onClicked: page.desk.start()
            }
            UInfo {
                about: qsTr("access keys")
                article: "keys"
                words: qsTr("With an access key a program, such as an AI client, asks the fleet server what you could ask in the console, in your name. You tick what it may do, from only reading to running commands, and it ends after the time you choose. Revoke it here at any time.")
            }
        }
        UText {
            objectName: "whyNotKey"
            visible: text !== ""
            width: parent.width
            text: page.desk.whyNotMake
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        FormField {
            visible: page.desk.signInAt !== ""
            width: parent.width
            label: qsTr("Sign in without a key")
            USelectable {
                objectName: "signInAt"
                width: parent.width
                text: page.desk.signInAt
                font.family: Theme.mono
                Accessible.name: qsTr("Address to sign in at")
            }
        }
        UButton {
            objectName: "copySignIn"
            visible: page.desk.signInAt !== ""
            text: qsTr("Copy command for Claude Code")
            onClicked: page.desk.copySignIn()
        }
    }
}
