import QtQuick
import Updraft.Style

Column {
    id: fields
    required property LocalAccountForm form
    spacing: 8
    FormField {
        width: parent.width
        label: qsTr("Do")
        USelect { objectName: "accountOp"; width: parent.width; model: fields.form.ops; currentIndex: fields.form.op; Accessible.name: qsTr("Do"); onActivated: index => fields.form.op = index }
    }
    FormField {
        width: parent.width
        label: qsTr("Account")
        problem: fields.form.nameProblem
        UField { objectName: "accountName"; width: parent.width; text: fields.form.name; wrong: fields.form.nameProblem !== ""; Accessible.name: qsTr("Account"); onTextEdited: fields.form.name = text }
    }
}
