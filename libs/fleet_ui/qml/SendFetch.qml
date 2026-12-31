import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

Column {
    id: fields
    required property FetchForm form
    spacing: 8
    FormField {
        width: parent.width
        label: qsTr("Address")
        problem: fields.form.addressProblem
        UField {
            objectName: "address"
            width: parent.width
            text: fields.form.address
            placeholderText: qsTr("An https address")
            wrong: fields.form.addressProblem !== ""
            Accessible.name: qsTr("Address")
            onTextEdited: fields.form.address = text
        }
    }
    FormField {
        width: parent.width
        label: qsTr("File name")
        problem: fields.form.nameProblem
        UField {
            objectName: "fileName"
            width: parent.width
            text: fields.form.name
            placeholderText: fields.form.given !== "" ? fields.form.given : qsTr("From the address")
            wrong: fields.form.nameProblem !== ""
            Accessible.name: qsTr("File name")
            onTextEdited: fields.form.name = text
        }
    }
    FormField {
        width: parent.width
        label: qsTr("SHA-256")
        problem: fields.form.shaProblem
        UField {
            objectName: "sha"
            width: parent.width
            text: fields.form.sha
            placeholderText: qsTr("64 hexadecimal digits")
            wrong: fields.form.shaProblem !== ""
            Accessible.name: qsTr("SHA-256")
            onTextEdited: fields.form.sha = text
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Size in bytes")
        problem: fields.form.sizeProblem
        hint: fields.form.note
        Row {
            width: parent.width
            spacing: 8
            UField {
                objectName: "size"
                width: 180
                text: fields.form.size
                wrong: fields.form.sizeProblem !== ""
                Accessible.name: qsTr("Size in bytes")
                onTextEdited: fields.form.size = text
            }
            UButton {
                objectName: "localCopy"
                visible: !fields.form.reading
                text: qsTr("From a local copy…")
                Accessible.name: qsTr("Take the SHA-256 and size from a local copy")
                onClicked: fields.form.chooseCopy()
            }
            UButton {
                objectName: "stopReading"
                visible: fields.form.reading
                text: qsTr("Stop")
                Accessible.name: qsTr("Stop reading the local copy")
                onClicked: fields.form.stopReading()
            }
        }
    }
    UBar {
        visible: fields.form.reading
        width: parent.width
        value: fields.form.progress
    }
}
