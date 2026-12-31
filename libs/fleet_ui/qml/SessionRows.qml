pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// Where somebody is signed in, each with a way to end it.
Column {
    id: rows
    required property SessionsList sessions
    property real inset: Theme.pad
    Repeater {
        model: rows.sessions.rows
        Item {
            id: row
            required property string key
            required property string text
            required property string line
            required property string whyNot
            objectName: "session-" + key
            width: rows.width
            height: said.height + 9
            Accessible.role: Accessible.ListItem
            Accessible.name: text + ", " + line
            Column {
                id: said
                x: rows.inset
                y: 4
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
                    color: Theme.muted
                    font.pixelSize: Theme.small
                    Accessible.ignored: true
                }
            }
            UButton {
                id: over
                objectName: "end-" + row.key
                anchors {
                    right: parent.right
                    rightMargin: rows.inset
                    verticalCenter: parent.verticalCenter
                }
                text: qsTr("End")
                Accessible.name: qsTr("End the session of %1").arg(row.text)
                enabled: row.whyNot === ""
                why: row.whyNot
                onClicked: rows.sessions.end(row.key)
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    UText {
        x: rows.inset
        width: parent.width - 2 * x
        topPadding: 6
        visible: text !== ""
        color: Theme.muted
        text: rows.sessions.state === SessionsList.Loading ? qsTr("Loading") : rows.sessions.state === SessionsList.Empty ? qsTr("Not signed in anywhere.") : ""
    }
    ToneNote {
        objectName: "sessionProblem"
        x: rows.inset
        width: parent.width - 2 * x
        text: rows.sessions.problem
        tone: 5
    }
    UButton {
        objectName: "sessionsAgain"
        x: rows.inset
        visible: rows.sessions.state === SessionsList.Failed
        kind: "quiet"
        text: qsTr("Try again")
        Accessible.name: qsTr("Load the sessions again")
        onClicked: rows.sessions.retry()
    }
}
