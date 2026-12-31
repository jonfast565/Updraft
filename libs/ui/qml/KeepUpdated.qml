import QtQuick
import Updraft.Style

// Asked once: whether Updraft may keep itself up to date.
USheet {
    id: sheet
    required property KeepUpdatedDesk desk
    objectName: "keepUpdated"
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
    Row {
        width: parent.width
        UText {
            width: parent.width - info.width
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Approved versions then install by themselves.")
            color: Theme.muted
        }
        UInfo {
            id: info
            objectName: "keepWhy"
            about: qsTr("updates of Updraft")
            words: sheet.desk.needsToken ? qsTr("Updraft gets them from its own project on GitHub, which is private for now. The token needs the right “Contents: read” there and stays on this computer. Nothing is sent about this computer.") : qsTr("Updraft gets them from its own project on GitHub. Nothing is sent about this computer.")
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
