import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// One choice of the chosen entry, by its name in the file: shown while the entry has it.
FormField {
    id: entry
    required property RecordForm form
    required property string of
    readonly property var options: form.choices[of] ?? []
    visible: form.values[of] !== undefined
    label: form.labels[of] ?? ""
    problem: form.problems[of] ?? ""
    USelect {
        objectName: entry.of
        width: parent.width
        model: entry.options.map(o => o.text)
        currentIndex: entry.options.findIndex(o => o.value === entry.form.values[entry.of])
        displayText: currentIndex < 0 ? qsTr("Choose") : currentText
        Accessible.name: entry.label
        onActivated: index => entry.form.set(entry.of, entry.options[index].value)
    }
}
