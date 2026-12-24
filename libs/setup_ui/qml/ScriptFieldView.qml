pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The control for one field of the script, with its problem under it.
FormField {
    id: view
    required property ScriptField entry
    readonly property bool box: entry.kind === ScriptField.Check
    readonly property string key: "field:" + entry.var
    readonly property Item input: body.item as Item
    signal browse
    label: box ? "" : entry.label
    problem: entry.problem
    hint: entry.hint
    Loader {
        id: body
        width: parent.width
        sourceComponent: [line, tick, folder, list, choices][view.entry.kind]
    }
    Component {
        id: line
        UField {
            objectName: view.key
            text: view.entry.text
            wrong: view.problem !== ""
            Accessible.name: view.entry.label
            Accessible.description: view.problem
            onTextEdited: view.entry.text = text
        }
    }
    Component {
        id: tick
        UCheck {
            objectName: view.key
            text: view.entry.label
            wrong: view.problem !== ""
            on: view.entry.on
            Accessible.description: view.problem
            onClicked: view.entry.on = !view.entry.on
        }
    }
    Component {
        id: folder
        FolderInput {
            key: view.key
            name: view.entry.label
            path: view.entry.text
            problem: view.problem
            onTyped: path => view.entry.text = path
            onBrowse: view.browse()
        }
    }
    Component {
        id: list
        USelect {
            objectName: view.key
            model: view.entry.options
            currentIndex: view.entry.options.indexOf(view.entry.text)
            Accessible.name: view.entry.label
            Accessible.description: view.problem
            onActivated: index => view.entry.text = view.entry.options[index]
        }
    }
    Component {
        id: choices
        Column {
            Repeater {
                model: view.entry.options
                URadio {
                    required property string modelData
                    objectName: view.key + ":" + modelData
                    width: parent.width
                    text: modelData
                    Accessible.name: view.entry.label + ": " + text
                    checked: view.entry.text === modelData
                    onToggled: view.entry.text = modelData
                }
            }
        }
    }
}
