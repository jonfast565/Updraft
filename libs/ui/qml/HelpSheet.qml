pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Asks whoever looks after this computer for help.
USheet {
    id: sheet
    required property HelpDesk help
    objectName: "helpSheet"
    title: qsTr("Ask for help")
    words: help.words
    about: qsTr("your request")
    info: qsTr("It goes to the people who look after this computer, with your account's name and the note. Their answer comes as a message here and is shown to whoever is at the screen then, so don't ask for passwords this way.")
    article: "ask-for-help"
    verb: qsTr("Send")
    stays: true
    ready: help.whyNotSend === ""
    why: help.whyNotSend
    first: topic
    onSubmitted: help.send()
    Connections {
        target: sheet.help
        function onAsked(): void {
            note.text = "";
            sheet.open();
        }
        function onSent(): void {
            sheet.close();
        }
    }
    FormField {
        width: parent.width
        label: qsTr("About")
        USelect {
            id: topic
            objectName: "helpSubject"
            width: parent.width
            model: sheet.help.subjects
            currentIndex: sheet.help.subject
            Accessible.name: qsTr("What it is about")
            onActivated: index => sheet.help.subject = index
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Note")
        problem: sheet.help.noteProblem
        hint: sheet.help.room
        UArea {
            id: note
            objectName: "helpNote"
            width: parent.width
            implicitHeight: Math.min(160, Math.max(72, contentHeight + topPadding + bottomPadding))
            wrong: sheet.help.noteProblem !== ""
            Accessible.name: qsTr("Note")
            onTextChanged: sheet.help.note = text
        }
    }
    UCheck {
        objectName: "helpAttach"
        width: parent.width
        text: qsTr("Send Updraft's last problems along")
        on: sheet.help.attach
        onClicked: sheet.help.attach = !sheet.help.attach
    }
    Flickable {
        id: box
        visible: sheet.help.problems.length > 0
        width: parent.width
        height: Math.min(110, lines.height)
        contentHeight: lines.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: lines
            width: box.width - 10
            Repeater {
                model: sheet.help.problems
                UText {
                    required property string modelData
                    objectName: "helpProblem"
                    width: lines.width
                    text: modelData
                    font.pixelSize: Theme.small
                    color: Theme.muted
                }
            }
        }
    }
    UText {
        objectName: "helpRefused"
        width: parent.width
        visible: text !== ""
        text: sheet.help.refused
        color: Theme.tones[5]
    }
}
