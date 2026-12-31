pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What goes into the package, for which system, and where it is saved.
USheet {
    id: sheet
    required property BuildForm form
    objectName: "buildSheet"
    title: qsTr("Build package")
    verb: form.replaces ? qsTr("Build…") : qsTr("Build")
    ready: form.whyNot === ""
    why: form.whyNot
    first: files.input
    component Folder: FormField {
        id: folder
        property alias input: path
        property alias value: path.text
        property string name
        signal typed(string text)
        signal chooseAsked
        width: parent?.width ?? 0
        Item {
            width: parent.width
            height: choose.height
            UField {
                id: path
                objectName: folder.name
                anchors {
                    left: parent.left
                    right: choose.left
                    rightMargin: 8
                }
                wrong: folder.problem !== ""
                Accessible.name: folder.label
                Accessible.description: folder.problem
                onTextEdited: folder.typed(text)
            }
            UButton {
                id: choose
                objectName: "choose-" + folder.name
                anchors.right: parent.right
                text: qsTr("Choose…")
                Accessible.name: qsTr("Choose: %1").arg(folder.label)
                onClicked: folder.chooseAsked()
            }
        }
    }
    Item {
        width: parent.width
        height: files.height
        Folder {
            id: files
            name: "payload"
            label: qsTr("Files folder")
            problem: sheet.form.payloadProblem
            value: sheet.form.payload
            onTyped: text => sheet.form.payload = text
            onChooseAsked: sheet.form.choosePayload()
        }
        UInfo {
            anchors {
                right: parent.right
                top: parent.top
                topMargin: -8
            }
            about: qsTr("the files folder")
            words: qsTr("The folder with everything your installer brings along. File \"bin\" in the script means bin in this folder. The whole folder goes into the package.")
        }
    }
    FormField {
        width: parent.width
        label: qsTr("System")
        USelect {
            objectName: "platform"
            width: parent.width
            model: sheet.form.platforms
            currentIndex: sheet.form.platform
            Accessible.name: qsTr("System")
            onActivated: index => sheet.form.platform = index
        }
    }
    Folder {
        name: "output"
        label: qsTr("Save in")
        problem: sheet.form.folderProblem
        value: sheet.form.folder
        onTyped: text => sheet.form.folder = text
        onChooseAsked: sheet.form.chooseFolder()
    }
    UText {
        objectName: "fileName"
        width: parent.width
        visible: sheet.form.fileName !== ""
        text: sheet.form.replaces ? qsTr("%1 is there already").arg(sheet.form.fileName) : sheet.form.fileName
        color: sheet.form.replaces ? Theme.tones[4] : Theme.muted
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
    }
}
