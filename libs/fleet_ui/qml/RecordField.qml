import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// One field of the chosen entry, by its name in the file: shown while the entry has it.
FormField {
    id: entry
    required property RecordForm form
    required property string of
    property string holder
    visible: form.values[of] !== undefined
    label: form.labels[of] ?? ""
    problem: form.problems[of] ?? ""
    Row {
        width: parent.width
        spacing: known.visible ? 4 : 0
        UField {
            objectName: entry.of
            width: parent.width - known.width - parent.spacing
            text: entry.form.values[entry.of] ?? ""
            placeholderText: entry.holder
            wrong: entry.problem !== ""
            Accessible.name: entry.label
            onTextEdited: entry.form.set(entry.of, text)
        }
        KnownNames {
            id: known
            objectName: "known-" + entry.of
            about: entry.label
            model: entry.form.offers[entry.of] ?? []
            onPicked: name => entry.form.set(entry.of, name)
        }
    }
}
