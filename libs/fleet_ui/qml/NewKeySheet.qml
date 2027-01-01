pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// Who a new key is for, and how they get it.
USheet {
    id: sheet
    required property NewKeyForm form
    objectName: "newKeySheet"
    title: qsTr("New key")
    about: qsTr("new keys")
    info: qsTr("With an approval key somebody approves commands, software and settings. It is made on the computer of whoever uses it and stays there. It counts once somebody with the main key grants it, which also says what it may approve. In a terminal, updraftctl cert request NAME makes one. A program gets an access key instead: it uses the server in your name and approves nothing with a key of its own.")
    article: "approval-key"
    width: 460
    stays: true
    verb: form.verb
    ready: form.whyNot === ""
    why: form.whyNot
    onSubmitted: form.go()
    onClosed: form.close()
    Connections {
        target: sheet.form
        function onAsked(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    Column {
        width: parent.width
        Repeater {
            model: sheet.form.choices
            URadio {
                required property int index
                required property string modelData
                objectName: "for" + index
                width: parent.width
                text: modelData
                checked: sheet.form.who === index
                onClicked: sheet.form.who = index
            }
        }
    }
    UText {
        objectName: "newKeyWords"
        width: parent.width
        visible: text !== ""
        text: sheet.form.words
    }
    FormField {
        visible: sheet.form.named
        width: parent.width
        label: qsTr("Your name in the fleet")
        problem: sheet.form.nameProblem
        hint: sheet.form.nameHint
        info: qsTr("The fleet knows you by this name: it stands beside everything you approve, in the console and in the history of machines. It can't be changed later.")
        UField {
            objectName: "newKeyName"
            width: parent.width
            text: sheet.form.name
            wrong: sheet.form.nameProblem !== ""
            Accessible.name: qsTr("Your name in the fleet")
            onTextEdited: sheet.form.name = text
            onAccepted: sheet.form.go()
        }
    }
    UText {
        objectName: "newKeyRefused"
        visible: text !== ""
        width: parent.width
        text: sheet.form.refused
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
