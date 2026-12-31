pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// The approval keys saved on this computer: whose they are, and which one approves. Only what is public about them.
Column {
    id: page
    required property SavedKeysDesk desk
    UText {
        objectName: "noKeys"
        visible: page.desk.rows.count === 0 && page.desk.trouble === ""
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 12
        text: qsTr("No key is saved on this computer.")
    }
    ToneNote {
        objectName: "keysTrouble"
        x: Theme.pad
        y: 12
        width: parent.width - 2 * x
        text: page.desk.trouble
        tone: 5
    }
    Repeater {
        model: page.desk.rows
        Item {
            id: saved
            required property string key
            required property string name
            required property string how
            required property int tone
            required property string age
            required property string whole
            required property string brief
            objectName: "key-" + brief
            width: page.width
            height: said.height + 17
            Column {
                id: said
                x: Theme.pad
                y: 8
                width: parent.width - x - off.width - Theme.pad - 8
                spacing: 3
                Row {
                    spacing: 10
                    UText {
                        text: saved.name
                        width: Math.min(implicitWidth, said.width - badge.width - 10)
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                    }
                    UBadge {
                        id: badge
                        objectName: "how"
                        text: saved.how
                        tone: saved.tone
                    }
                }
                USelectable {
                    width: parent.width
                    text: saved.whole
                    font.family: Theme.mono
                    font.pixelSize: Theme.small
                    Accessible.name: qsTr("Fingerprint: %1").arg(text)
                }
                UText {
                    text: saved.age
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
            }
            UButton {
                id: off
                objectName: "remove-" + saved.brief
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                }
                y: 8
                text: qsTr("Remove…")
                Accessible.name: qsTr("Remove the key %1 of %2").arg(saved.brief).arg(saved.name)
                onClicked: page.desk.remove(saved.key)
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
        Row {
            spacing: 4
            UButton {
                objectName: "addKey"
                kind: "main"
                text: qsTr("Choose key file…")
                enabled: page.desk.whyNotAdd === ""
                why: page.desk.whyNotAdd
                onClicked: page.desk.add()
            }
            UInfo {
                about: qsTr("the saved keys")
                article: "approval-key"
                words: page.desk.words
            }
        }
        UText {
            objectName: "whyNotAdd"
            width: parent.width
            visible: text !== ""
            text: page.desk.whyNotAdd
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        ToneNote {
            objectName: "keysSaid"
            width: parent.width
            text: page.desk.said
            tone: page.desk.saidTone
        }
    }
}
