import QtQuick
import Updraft.Style
import Updraft.Fleet.Core

FormField {
    id: field
    required property HowLong time
    problem: time.problem
    hint: time.hint
    Column {
        width: parent.width
        spacing: 4
        USelect {
            objectName: "howLong"
            width: parent.width
            model: field.time.names
            currentIndex: field.time.chosen
            Accessible.name: field.label
            onActivated: index => field.time.chosen = index
        }
        UField {
            objectName: "howLongMinutes"
            visible: field.time.typing
            width: 140
            text: field.time.minutes
            wrong: field.time.problem !== ""
            Accessible.name: qsTr("Minutes")
            onTextEdited: field.time.minutes = text
        }
    }
}
