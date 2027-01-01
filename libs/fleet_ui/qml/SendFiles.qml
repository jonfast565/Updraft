pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// A file operation: what, with which files, and where to.
Column {
    id: fields
    required property FileForm form
    readonly property string placeWords: qsTr("{programs}, {people}, {shared}, {settings}, {logs} and {temp} stand for the folder each system has for it. {logs} is /var/log on Linux, /Library/Logs on a Mac and C:\\Windows\\Logs on Windows. So {logs}/acme fits all three. A machine without such a folder says so and does nothing.")
    spacing: 8
    FormField {
        width: parent.width
        label: qsTr("What to do")
        USelect {
            objectName: "fileKind"
            width: parent.width
            model: fields.form.kinds
            currentIndex: fields.form.kind
            Accessible.name: qsTr("What to do")
            onActivated: index => fields.form.kind = index
        }
    }
    FormField {
        visible: fields.form.sends
        width: parent.width
        label: qsTr("From this computer")
        Column {
            width: parent.width
            spacing: 6
            Names {
                objectName: "localFiles"
                rows: fields.form.files
                name: qsTr("From this computer")
                onDropped: key => fields.form.dropFile(key)
            }
            Row {
                spacing: 8
                UButton {
                    objectName: "addFiles"
                    text: qsTr("Add files…")
                    onClicked: fields.form.chooseFiles()
                }
                UButton {
                    objectName: "addFolder"
                    text: qsTr("Add a folder…")
                    onClicked: fields.form.chooseFolder()
                }
            }
        }
    }
    FormField {
        visible: !fields.form.sends
        width: parent.width
        label: qsTr("On the machines")
        info: fields.placeWords
        problem: fields.form.pathProblem
        Column {
            width: parent.width
            spacing: 6
            Names {
                objectName: "machinePaths"
                visible: fields.form.several && count > 0
                rows: fields.form.paths
                name: qsTr("On the machines")
                onDropped: key => fields.form.dropPath(key)
            }
            Row {
                width: parent.width
                spacing: 8
                SuggestField {
                    objectName: "machinePath"
                    width: parent.width - (add.visible ? add.width + 8 : 0)
                    name: qsTr("Path on the machines")
                    placeholder: qsTr("A whole path, or one that begins with a place")
                    options: fields.form.places
                    text: fields.form.path
                    wrong: fields.form.pathProblem !== ""
                    onEdited: text => fields.form.path = text
                }
                UButton {
                    id: add
                    objectName: "addPath"
                    visible: fields.form.several
                    text: qsTr("Add")
                    Accessible.name: qsTr("Add another path")
                    enabled: fields.form.path !== "" && fields.form.pathProblem === ""
                    onClicked: fields.form.addPath()
                }
            }
        }
    }
    FormField {
        visible: fields.form.hasFolder
        width: parent.width
        label: qsTr("Into the folder")
        info: fields.placeWords
        problem: fields.form.toProblem
        SuggestField {
            objectName: "intoFolder"
            width: parent.width
            name: qsTr("Into the folder")
            placeholder: qsTr("A whole path, or one that begins with a place")
            options: fields.form.places
            text: fields.form.to
            wrong: fields.form.toProblem !== ""
            onEdited: text => fields.form.to = text
        }
    }
    FormField {
        visible: fields.form.hasName
        width: parent.width
        label: qsTr("New name")
        problem: fields.form.toProblem
        UField {
            objectName: "newName"
            width: parent.width
            text: fields.form.to
            wrong: fields.form.toProblem !== ""
            Accessible.name: qsTr("New name")
            onTextEdited: fields.form.to = text
        }
    }
    UCheck {
        objectName: "replace"
        visible: fields.form.mayReplace
        width: parent.width
        text: qsTr("Replace what has the same name there")
        on: fields.form.replace
        onClicked: fields.form.replace = !fields.form.replace
    }
    component Names: Rectangle {
        id: box
        property alias rows: list.model
        property alias name: list.name
        readonly property alias count: list.count
        signal dropped(string key)
        visible: count > 0
        width: parent.width
        height: Math.min(150, list.contentHeight + 4)
        color: Theme.page
        border.width: 1
        border.color: Theme.line
        UList {
            id: list
            anchors {
                fill: parent
                margins: 1
            }
            focus: false
            delegate: UListRow {
                id: row
                required text
                required line
                tail: UIconButton {
                    objectName: "drop-" + row.text
                    glyph: UIcon.Cancel
                    text: qsTr("Leave out")
                    onClicked: box.dropped(row.key)
                }
            }
        }
    }
}
