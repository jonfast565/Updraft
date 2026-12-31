import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

Column {
    id: fields
    required property MessageForm form
    spacing: 8
    FormField {
        width: parent.width
        label: qsTr("Title")
        problem: fields.form.titleProblem
        UField {
            objectName: "messageTitle"
            width: parent.width
            text: fields.form.title
            wrong: fields.form.titleProblem !== ""
            Accessible.name: qsTr("Title")
            onTextEdited: fields.form.title = text
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Message")
        problem: fields.form.textProblem
        hint: fields.form.room
        UArea {
            objectName: "messageText"
            width: parent.width
            implicitHeight: Math.max(96, contentHeight + topPadding + bottomPadding)
            text: fields.form.text
            wrong: fields.form.textProblem !== ""
            Accessible.name: qsTr("Message")
            onTextChanged: fields.form.text = text
        }
    }
    UCheck {
        objectName: "messageUrgent"
        width: parent.width
        text: qsTr("Urgent")
        hint: qsTr("Opens a window that stays until it is closed")
        on: fields.form.urgent
        onClicked: fields.form.urgent = !fields.form.urgent
    }
}
