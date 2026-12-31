import QtQuick
import Updraft.Style

// What "Get software" asks before it does something.
Item {
    id: all
    required property SoftwareDesk software
    property int matter: SoftwareDesk.Nothing
    Connections {
        target: all.software
        function onAsked(): void {
            all.matter = all.software.matter;
            sure.visible = all.matter === SoftwareDesk.Remove || all.matter === SoftwareDesk.All;
            request.visible = all.matter === SoftwareDesk.Request;
        }
    }
    USheet {
        id: sure
        objectName: "softwareSure"
        title: all.software.question
        words: all.software.consequence
        verb: all.software.verb
        danger: all.matter === SoftwareDesk.Remove
        onAccepted: all.software.confirm()
        onRejected: all.software.forget()
    }
    USheet {
        id: request
        objectName: "softwareRequest"
        readonly property string problem: visible ? all.software.noteProblem(note.text) : ""
        title: all.software.question
        words: all.software.consequence
        verb: all.software.verb
        first: note
        ready: problem === ""
        onAboutToShow: note.text = ""
        onAccepted: all.software.confirm(note.text)
        onRejected: all.software.forget()
        FormField {
            width: parent.width
            label: qsTr("Note")
            hint: qsTr("Optional")
            problem: request.problem
            UArea {
                id: note
                objectName: "requestNote"
                width: parent.width
                wrong: request.problem !== ""
                Accessible.name: qsTr("Note")
                Accessible.description: request.problem
            }
        }
    }
}
