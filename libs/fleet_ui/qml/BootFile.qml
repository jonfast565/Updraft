import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// A file the boot server holds: its name there, and the hash that is its identity.
FormField {
    id: row
    required property BootProfilesForm form
    required property string key
    required property bool needed
    required property bool driver
    required property string name
    required property string sha
    required property string nameProblem
    required property string shaProblem
    required property var known
    problem: [nameProblem, shaProblem].filter(p => p !== "").join(" ")
    Row {
        id: line
        readonly property real free: width - copy.width - (names.visible ? names.width + spacing : 0) - (drop.visible ? drop.width + spacing : 0) - 2 * spacing
        width: parent.width
        spacing: 4
        UField {
            objectName: row.key + ".name"
            width: line.free * 0.45
            text: row.name
            placeholderText: qsTr("File name")
            wrong: row.nameProblem !== ""
            Accessible.name: qsTr("%1: file name").arg(row.label)
            onTextEdited: row.form.set(row.key + ".name", text)
        }
        KnownNames {
            id: names
            objectName: "known-" + row.key
            about: row.label
            model: row.known
            onPicked: name => row.form.take(row.key, name)
        }
        UField {
            objectName: row.key + ".sha256"
            width: line.free * 0.55
            text: row.sha
            placeholderText: qsTr("SHA-256")
            wrong: row.shaProblem !== ""
            font.family: Theme.mono
            Accessible.name: qsTr("%1: SHA-256").arg(row.label)
            onTextEdited: row.form.set(row.key + ".sha256", text)
        }
        UButton {
            id: copy
            objectName: "copy-" + row.key
            text: qsTr("Local copy…")
            enabled: row.form.reading === ""
            why: qsTr("Another one is being read.")
            Accessible.name: qsTr("%1: take the SHA-256 from a local copy").arg(row.label)
            onClicked: row.form.chooseCopy(row.key)
        }
        UIconButton {
            id: drop
            objectName: "drop-" + row.key
            visible: row.driver
            width: visible ? implicitWidth : 0
            glyph: UIcon.Cancel
            text: qsTr("Remove this driver")
            onClicked: row.form.removeDriver(row.key)
        }
    }
}
