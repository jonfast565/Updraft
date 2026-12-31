pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Packager
import Updraft.Style

// Saving what a machine sent back, or only looking at the pictures in it.
USheet {
    id: sheet
    required property FilesDesk desk
    objectName: "filesSheet"
    title: qsTr("Save files")
    width: 520
    stays: true
    verb: qsTr("Save")
    ready: desk.whyNot === ""
    why: desk.whyNot
    onSubmitted: desk.save()
    onClosed: desk.close()
    Connections {
        target: sheet.desk
        function onAsked(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    Item {
        width: parent.width
        height: Math.max(told.height, info.height)
        UText {
            id: told
            width: parent.width - info.width - 4
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Only the key that approved the command opens them.")
            color: Theme.muted
        }
        UInfo {
            id: info
            anchors.right: parent.right
            about: qsTr("collected files")
            words: qsTr("The machine sealed them to that key, so the server cannot read them. With two approvals it is the first person's key. They are saved as one .tar archive. Treat them as untrusted files.")
        }
    }
    KeyEntry {
        width: parent.width
        model: sheet.desk.key
    }
    FormField {
        width: parent.width
        label: qsTr("Save as")
        problem: sheet.desk.pathProblem
        Item {
            width: parent.width
            height: path.height
            UField {
                id: path
                objectName: "filesPath"
                width: parent.width - pick.width - 8
                text: sheet.desk.path
                wrong: sheet.desk.pathProblem !== ""
                Accessible.name: qsTr("Save as")
                onTextEdited: sheet.desk.path = text
            }
            UButton {
                id: pick
                objectName: "filesPick"
                anchors.right: parent.right
                text: qsTr("Choose…")
                Accessible.name: qsTr("Choose where to save")
                onClicked: sheet.desk.choosePath()
            }
        }
    }
    UButton {
        objectName: "showPictures"
        visible: sheet.desk.hasPictures && sheet.desk.pictures.length === 0
        text: qsTr("Show pictures")
        enabled: sheet.desk.key.ready
        why: qsTr("Choose the key first.")
        onClicked: sheet.desk.showPictures()
    }
    UChoice {
        objectName: "pictures"
        visible: sheet.desk.pictures.length > 1
        name: qsTr("Virtual machine")
        options: sheet.desk.pictures
        current: sheet.desk.picture
        onPicked: index => sheet.desk.picture = index
    }
    Picture {
        objectName: "picture"
        visible: sheet.desk.pictures.length > 0
        width: parent.width
        height: 300
        image: sheet.desk.image
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("The screen of %1").arg(sheet.desk.pictures[sheet.desk.picture] ?? "")
    }
    UText {
        objectName: "filesDoubt"
        width: parent.width
        visible: text !== ""
        text: sheet.desk.doubt
        color: Theme.tones[4]
    }
    UText {
        objectName: "filesProblem"
        width: parent.width
        visible: text !== ""
        text: sheet.desk.problem
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
