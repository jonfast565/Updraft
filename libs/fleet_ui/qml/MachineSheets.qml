pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The sheets about the machines chosen: their tags and note, and forgetting them.
Item {
    id: all
    required property MachinesDesk desk
    readonly property MachineAbout about: desk.about
    Connections {
        target: all.desk
        function onForgetAsked(title: string, words: string): void { forgetting.title = title; forgetting.words = words; forgetting.open(); }
    }
    Connections {
        target: all.about
        function onAsked(): void { tag.text = ""; note.text = all.about.note; sheet.open(); }
    }
    USheet { id: forgetting; objectName: "forgetSheet"; verb: qsTr("Forget"); danger: true; onAccepted: all.desk.forget() }
    USheet {
        id: sheet
        objectName: "aboutSheet"
        readonly property string tagProblem: visible ? all.about.tagProblem(tag.text) : ""
        readonly property string noteProblem: visible ? all.about.noteProblem(note.text) : ""
        title: visible ? all.about.title : ""
        verb: qsTr("Save")
        first: tag
        ready: tagProblem === "" && noteProblem === "" && (all.about.different || tag.text.trim() !== "" || note.text !== all.about.note)
        onAccepted: { all.about.add(tag.text); all.about.save(note.text); }
        FormField {
            width: parent.width
            label: qsTr("Tags")
            problem: sheet.tagProblem
            hint: qsTr("Return adds it.")
            UField { id: tag; objectName: "newTag"; width: parent.width; placeholderText: qsTr("Add a tag"); wrong: sheet.tagProblem !== ""; Accessible.name: qsTr("Add a tag"); onAccepted: if (text.trim() === "") { if (sheet.ready) sheet.accept(); } else if (all.about.add(text)) text = "" }
        }
        Flow {
            width: parent.width
            spacing: 4
            visible: tag.activeFocus && offered.count > 0
            Repeater {
                id: offered
                model: all.about.tags.count >= 0 && sheet.visible ? all.about.suggestions(tag.text) : []
                UChip { required property string modelData; text: modelData; glyph: UIcon.None; hint: qsTr("Add"); focusPolicy: Qt.NoFocus; onClicked: { all.about.add(modelData); tag.text = ""; } }
            }
        }
        Flow {
            width: parent.width
            spacing: 4
            Repeater {
                model: all.about.tags
                UChip {
                    id: one
                    required text
                    required property string key
                    required property int change
                    objectName: "tag-" + key
                    gone: one.change === MachineAbout.Removed
                    glyph: one.gone ? UIcon.Rollback : UIcon.Cancel
                    hint: one.gone ? qsTr("Keep it") : qsTr("Remove")
                    onClicked: all.about.flip(key)
                }
            }
        }
        FormField {
            width: parent.width
            visible: !all.about.several
            label: qsTr("Note")
            problem: sheet.noteProblem
            UArea { id: note; objectName: "note"; width: parent.width; wrong: sheet.noteProblem !== ""; Accessible.name: qsTr("Note") }
        }
    }
}
