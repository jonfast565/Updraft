import QtQuick
import Updraft.Style

Column {
    id: fields
    required property LocalAccountForm form
    spacing: 8
    FormField {
        width: parent.width
        label: qsTr("Do")
        USelect {
            objectName: "accountOp"
            width: parent.width
            model: fields.form.ops
            currentIndex: fields.form.op
            Accessible.name: qsTr("Do")
            onActivated: index => fields.form.op = index
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Account")
        problem: fields.form.nameProblem
        hint: fields.form.nameHint
        Column {
            width: parent.width
            spacing: 4
            USelect {
                objectName: "accountChoice"
                visible: fields.form.names.length > 0
                width: parent.width
                model: fields.form.names
                currentIndex: fields.form.chosen
                displayText: currentIndex < 0 ? qsTr("Choose") : currentText
                Accessible.name: qsTr("Account")
                onActivated: index => fields.form.chosen = index
            }
            UField {
                objectName: "accountName"
                visible: fields.form.typing
                width: parent.width
                text: fields.form.name
                wrong: fields.form.nameProblem !== ""
                Accessible.name: qsTr("Name of the account")
                onTextEdited: fields.form.name = text
            }
        }
    }
    HowLongField {
        visible: fields.form.timed
        width: parent.width
        label: qsTr("For how long")
        time: fields.form.howLong
    }
}
