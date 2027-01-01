import QtQuick
import Updraft.Style

// To make this computer part of a fleet.
USheet {
    id: sheet
    required property JoinForm form
    objectName: "joinSheet"
    title: qsTr("Join a fleet")
    verb: form.asksFirst ? qsTr("Join…") : qsTr("Join")
    stays: true
    ready: form.whyNot === ""
    why: form.whyNot
    first: code
    onSubmitted: form.send()
    Connections {
        target: sheet.form
        function onAsked(): void {
            sheet.open();
        }
        function onJoined(): void {
            sheet.close();
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Code")
        info: qsTr("Whoever looks after the fleet makes it in Updraft Fleet, under Machines, Joining. It says which fleet this computer joins, and works only for a while.")
        problem: sheet.form.codeProblem
        UField {
            id: code
            objectName: "joinCode"
            width: parent.width
            text: sheet.form.code
            wrong: sheet.form.codeProblem !== ""
            Accessible.name: qsTr("Code")
            onTextEdited: sheet.form.code = text
        }
    }
    Row {
        UText {
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Only when the server is on another network:")
            color: Theme.muted
        }
        UInfo {
            about: qsTr("a server on another network")
            words: qsTr("On the server's own network the code is enough: this computer finds the server with it and checks that it is the right one. From another network it can't look, so it needs the server's address and the fleet's root certificate. Compare the certificate's fingerprint with the one you were given.")
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Root certificate, or the settings file from the console")
        problem: sheet.form.rootProblem
        UButton {
            id: choose
            objectName: "joinRoot"
            text: qsTr("Choose file…")
            Accessible.name: qsTr("Choose the root certificate or settings file")
            onClicked: sheet.form.choose()
        }
    }
    USelectable {
        objectName: "joinPrint"
        width: parent.width
        visible: sheet.form.root !== ""
        text: sheet.form.root
        font.family: Theme.mono
        font.pixelSize: Theme.small
    }
    UCheck {
        objectName: "joinCompared"
        width: parent.width
        visible: sheet.form.root !== ""
        text: qsTr("This is the fingerprint they gave me")
        on: sheet.form.compared
        onClicked: sheet.form.compared = !sheet.form.compared
    }
    FormField {
        width: parent.width
        label: qsTr("Server")
        problem: sheet.form.serverProblem
        UField {
            objectName: "joinServer"
            width: parent.width
            text: sheet.form.server
            wrong: sheet.form.serverProblem !== ""
            Accessible.name: qsTr("Server")
            onTextEdited: sheet.form.server = text
        }
    }
    UText {
        objectName: "joinRefused"
        width: parent.width
        visible: text !== ""
        text: sheet.form.refused
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
