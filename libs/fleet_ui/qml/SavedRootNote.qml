import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// That the main key is kept on this computer, and what can be done about it.
Column {
    id: note
    required property SavedRoot root
    spacing: 4
    Item {
        visible: kept.text !== ""
        width: parent.width
        height: Math.max(kept.height, act.height)
        ToneNote {
            id: kept
            objectName: "rootKept"
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - act.width - why.width - 16
            text: note.root.text
            tone: note.root.tone
        }
        UButton {
            id: act
            objectName: "rootKeptAct"
            anchors {
                right: why.left
                rightMargin: 4
            }
            text: note.root.copied ? qsTr("Forget now…") : qsTr("Save a copy…")
            Accessible.name: note.root.copied ? qsTr("Forget the saved main key now") : qsTr("Save a copy of the main key")
            onClicked: note.root.copied ? note.root.forget() : note.root.saveCopy()
        }
        UInfo {
            id: why
            anchors {
                right: parent.right
                verticalCenter: act.verticalCenter
            }
            about: qsTr("the saved main key")
            article: "lost-or-stolen-key"
            words: qsTr("Whoever gets into this computer controls the whole fleet with it. It is forgotten after 30 days, but never while there is no copy: without it nobody could be added or renewed. Keep the copy on a drive that is not always connected.")
        }
    }
    ToneNote {
        objectName: "rootKeptProblem"
        width: parent.width
        text: note.root.problem
        tone: 5
    }
}
