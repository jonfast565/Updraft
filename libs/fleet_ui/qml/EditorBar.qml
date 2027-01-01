pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Over the script: how it is written, and its menus: on a Mac, too, where the console has no menu bar.
Item {
    id: bar
    required property ScriptEditorDesk desk
    required property EditorActions acts
    readonly property ScriptSource source: desk.source
    implicitHeight: Theme.control + 12
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    Row {
        x: 6
        y: 6
        Row {
            rightPadding: 8
            UButton {
                id: file
                objectName: "fileMenu"
                kind: "quiet"
                menu: true
                text: qsTr("File")
                onClicked: fileMenu.popup(file, 0, file.height)
            }
            UButton {
                id: edit
                objectName: "editMenu"
                kind: "quiet"
                menu: true
                text: qsTr("Edit")
                onClicked: editMenu.popup(edit, 0, edit.height)
            }
        }
        Row {
            spacing: 8
            USelect {
                objectName: "language"
                width: 140
                model: bar.source.languages
                currentIndex: bar.source.language
                Accessible.name: qsTr("Language")
                onActivated: index => bar.source.language = index
            }
            USelect {
                objectName: "lineEnds"
                width: 80
                model: bar.source.lineEnds
                currentIndex: bar.source.lineEnd
                Accessible.name: qsTr("Line ends")
                onActivated: index => bar.source.lineEnd = index
            }
            USelect {
                objectName: "indent"
                width: 100
                model: bar.source.indents
                currentIndex: bar.source.indent
                Accessible.name: qsTr("Indent with")
                onActivated: index => bar.source.indent = index
            }
        }
    }
    Row {
        anchors {
            right: parent.right
            rightMargin: Theme.pad
        }
        y: 6
        spacing: 4
        UButton {
            objectName: "checkSyntax"
            text: qsTr("Check syntax")
            onClicked: bar.desk.checkSyntax()
        }
        UInfo {
            about: qsTr("the syntax check")
            words: qsTr("Reads the script with the interpreter on this computer, such as bash -n or PowerShell's parser, and marks the lines with mistakes. Nothing runs. It can't be done for an interpreter this computer doesn't have.")
        }
    }
    UMenu {
        id: fileMenu
        UMenuItem {
            action: bar.acts.fresh
        }
        UMenuItem {
            action: bar.acts.load
        }
        UMenuItem {
            action: bar.acts.save
        }
        UMenuItem {
            action: bar.acts.saveAs
        }
        UMenu {
            id: starts
            title: qsTr("New from template")
            Instantiator {
                model: bar.source.templates
                UMenuItem {
                    required property int index
                    required property string modelData
                    text: modelData
                    onTriggered: bar.acts.docs.startFrom(index)
                }
                onObjectAdded: (index, object) => starts.insertItem(index, object as Item)
                onObjectRemoved: (index, object) => starts.removeItem(object as Item)
            }
        }
        UMenu {
            id: lately
            title: qsTr("Open recent")
            enabled: bar.acts.docs.recent.length > 0
            Instantiator {
                model: bar.acts.docs.recent
                UMenuItem {
                    required property var modelData
                    text: qsTr("%1 – %2").arg(modelData.name).arg(modelData.folder)
                    onTriggered: bar.acts.docs.openRecent(modelData.path)
                }
                onObjectAdded: (index, object) => lately.insertItem(index, object as Item)
                onObjectRemoved: (index, object) => lately.removeItem(object as Item)
            }
        }
        UMenuItem {
            action: bar.acts.shut
        }
    }
    UMenu {
        id: editMenu
        UMenuItem {
            action: bar.acts.undo
        }
        UMenuItem {
            action: bar.acts.redo
        }
        UMenuItem {
            objectName: "menuFind"
            action: bar.acts.find
        }
        UMenuItem {
            action: bar.acts.next
        }
        UMenuItem {
            action: bar.acts.previous
        }
        UMenuItem {
            objectName: "menuReplace"
            action: bar.acts.replace
        }
        UMenuItem {
            action: bar.acts.line
        }
        UMenuItem {
            action: bar.acts.indent
        }
        UMenuItem {
            action: bar.acts.unindent
        }
        UMenuItem {
            action: bar.acts.comment
        }
        UMenuItem {
            action: bar.acts.complete
        }
        UMenuItem {
            action: bar.acts.larger
        }
        UMenuItem {
            action: bar.acts.smaller
        }
        UMenuItem {
            action: bar.acts.normal
        }
    }
}
