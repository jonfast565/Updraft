import QtQuick
import Updraft.Style

// To administer this computer for a time: for how long, and what for.
USheet {
    id: sheet
    required property RightsDesk rights
    objectName: "rightsSheet"
    title: rights.asking ? qsTr("Ask for administrator rights") : qsTr("Become administrator")
    verb: rights.asking ? qsTr("Send") : qsTr("Become administrator")
    stays: true
    ready: rights.whyNotSend === ""
    why: rights.whyNotSend
    first: reason
    onSubmitted: rights.send()
    Connections {
        target: sheet.rights
        function onAsked(): void {
            sheet.open();
        }
        function onSent(): void {
            sheet.close();
        }
    }
    FormField {
        width: parent.width
        label: qsTr("What for")
        info: sheet.rights.asking ? qsTr("The people who look after this computer read this reason, with your account's name, and decide. You get the answer here.") : qsTr("The reason goes into this computer's history and to the people who look after it, with your account's name and the time.")
        problem: sheet.rights.reasonProblem
        UField {
            id: reason
            objectName: "rightsReason"
            width: parent.width
            text: sheet.rights.reason
            wrong: sheet.rights.reasonProblem !== ""
            Accessible.name: qsTr("What for")
            onTextEdited: sheet.rights.reason = text
        }
    }
    FormField {
        width: parent.width
        label: qsTr("For how long")
        USelect {
            objectName: "rightsLength"
            width: parent.width
            model: sheet.rights.lengths
            currentIndex: sheet.rights.length
            Accessible.name: qsTr("For how long")
            onActivated: index => sheet.rights.length = index
        }
    }
    UText {
        objectName: "rightsRefused"
        width: parent.width
        visible: text !== ""
        text: sheet.rights.refused
        color: Theme.tones[5]
    }
}
