import QtQuick
import Updraft.Style

// Asked once: whether Updraft may keep itself up to date.
USheet {
    id: sheet
    required property KeepUpdatedDesk desk
    objectName: "keepUpdated"
    about: qsTr("updates of Updraft")
    info: qsTr("This computer looks for new versions of Updraft in its project on GitHub and installs one by itself once it is approved. Nothing about this computer is sent.") + (desk.needsToken ? " " + qsTr("The project is private for now, so a GitHub token is needed. Give it the right “Contents: read” for that project and nothing else. It stays on this computer.") : "")
    title: qsTr("Keep Updraft up to date?")
    verb: desk.asksFirst ? qsTr("Turn on…") : qsTr("Turn on")
    leave: qsTr("Not now")
    stays: true
    ready: desk.whyNot === ""
    why: desk.whyNot
    first: desk.needsToken ? token : info
    onSubmitted: desk.turnOn()
    onRejected: desk.leave()
    Connections {
        target: sheet.desk
        function onAsked(): void {
            sheet.open();
        }
        function onTurnedOn(): void {
            sheet.close();
        }
    }
    FormField {
        width: parent.width
        visible: sheet.desk.needsToken
        label: qsTr("GitHub token")
        UField {
            id: token
            objectName: "keepToken"
            width: parent.width
            echoMode: TextInput.Password
            text: sheet.desk.token
            wrong: sheet.desk.refused !== ""
            Accessible.name: qsTr("GitHub token")
            onTextEdited: sheet.desk.token = text
            onAccepted: sheet.desk.turnOn()
        }
    }
    UText {
        objectName: "keepRefused"
        width: parent.width
        visible: text !== ""
        text: sheet.desk.refused
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
