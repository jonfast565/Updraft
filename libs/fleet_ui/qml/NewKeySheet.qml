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
        text: sheet.form.words
    }
    FormField {
        visible: sheet.form.named
        width: parent.width
        label: qsTr("Your name in the fleet")
        problem: sheet.form.nameProblem
        hint: sheet.form.nameHint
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
