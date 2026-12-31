import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

Column {
    id: fields
    required property PackagesForm form
    spacing: 8
    FormField {
        width: parent.width
        label: qsTr("Operation")
        Row {
            width: parent.width
            spacing: 4
            USelect {
                objectName: "packagesOp"
                width: parent.width - why.width - 4
                model: fields.form.ops
                currentIndex: fields.form.op
                Accessible.name: qsTr("Operation")
                onActivated: index => fields.form.op = index
            }
            UInfo {
                id: why
                about: qsTr("this operation")
                words: fields.form.about
            }
        }
    }
    PickList {
        objectName: "packageNames"
        visible: fields.form.takesNames
        width: parent.width
        label: fields.form.takesKbs ? qsTr("Updates") : qsTr("Software")
        placeholder: fields.form.takesKbs ? "KB5034441" : qsTr("Another name")
        model: fields.form.names
    }
    FormField {
        visible: fields.form.takesDay
        width: parent.width
        label: qsTr("Until")
        problem: fields.form.dayProblem
        UField {
            objectName: "until"
            width: 140
            text: fields.form.day
            wrong: fields.form.dayProblem !== ""
            Accessible.name: qsTr("Until, year-month-day")
            onTextEdited: fields.form.day = text
        }
    }
}
