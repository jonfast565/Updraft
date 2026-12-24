import QtQuick
import Updraft.Style

// Where the result goes.
Column {
    id: fields
    required property OutputModel model
    readonly property real cell: width >= 440 ? Math.floor((width - 10) / 2) : width
    spacing: 8
    Row {
        spacing: 4
        UCheck { objectName: "release"; text: qsTr("Signed release"); on: fields.model.release; onClicked: fields.model.release = !fields.model.release }
        UInfo {
            about: qsTr("signed releases")
            words: qsTr("Signs it with your key and puts it into an update folder, ready to copy to your server, or on GitHub. Machines get it once a policy names this version. The key never leaves this computer.")
        }
    }
    Flow {
        visible: fields.model.release
        width: parent.width
        spacing: 10
        FormField {
            width: fields.cell
            label: qsTr("Release to")
            USelect { objectName: "place"; width: parent.width; model: fields.model.places; currentIndex: fields.model.place; Accessible.name: qsTr("Release to"); onActivated: index => fields.model.place = index }
        }
        FormField {
            visible: fields.model.onGitHub
            width: fields.cell
            label: qsTr("Repository")
            problem: fields.model.repoProblem
            UField { objectName: "repo"; width: parent.width; text: fields.model.repo; placeholderText: qsTr("acme/app"); wrong: fields.model.repoProblem !== ""; Accessible.name: qsTr("Repository"); onTextEdited: fields.model.repo = text }
        }
    }
    FormField {
        id: folderRow
        visible: !fields.model.onGitHub
        width: parent.width
        label: fields.model.release ? qsTr("Update folder") : qsTr("Save in")
        problem: fields.model.folderProblem
        Item {
            width: parent.width
            height: choose.height
            UField { objectName: "output"; anchors { left: parent.left; right: choose.left; rightMargin: 8 } text: fields.model.folder; wrong: fields.model.folderProblem !== ""; Accessible.name: folderRow.label; onTextEdited: fields.model.folder = text }
            UButton { id: choose; objectName: "chooseOutput"; anchors.right: parent.right; text: qsTr("Choose…"); Accessible.name: qsTr("Choose: %1").arg(folderRow.label); onClicked: fields.model.chooseFolder() }
        }
    }
    FormField {
        visible: fields.model.onGitHub
        width: parent.width
        label: qsTr("GitHub token")
        problem: fields.model.tokenProblem
        UField {
            objectName: "token"
            width: parent.width
            echoMode: TextInput.Password
            text: fields.model.token
            placeholderText: fields.model.tokenSaved ? qsTr("Saved on this computer") : qsTr("Needs write access to the repository")
            wrong: fields.model.tokenProblem !== ""
            Accessible.name: qsTr("GitHub token")
            onTextEdited: fields.model.token = text
        }
    }
    KeyEntry { visible: fields.model.release; width: parent.width; model: fields.model.key }
    FormField {
        visible: fields.model.release
        width: parent.width
        label: qsTr("What's new")
        UArea { objectName: "notes"; width: parent.width; text: fields.model.notes; Accessible.name: qsTr("What's new"); onTextChanged: if (activeFocus) fields.model.notes = text }
    }
}
