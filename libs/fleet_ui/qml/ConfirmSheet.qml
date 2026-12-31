import QtQuick
import Updraft.Style

// The code from the authenticator app, before the server approves something.
USheet {
    id: sheet
    required property ConfirmDesk desk
    property bool here: true   // the window it is in is the one that is used
    objectName: "confirmSheet"
    title: qsTr("Enter your code")
    words: qsTr("From your authenticator app, or a recovery code. The server approves for you for 15 minutes.")
    verb: desk.busy ? qsTr("Checking") : qsTr("Continue")
    ready: !desk.busy && digits.text.trim() !== ""
    stays: true
    first: digits
    onAboutToShow: digits.text = ""
    onSubmitted: desk.confirm(digits.text)
    onClosed: {
        digits.text = "";
        desk.close();
    }
    Connections {
        target: sheet.desk
        function onAsked(): void {
            if (sheet.here) {
                sheet.open();
            }
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Code")
        UField {
            id: digits
            objectName: "confirmCode"
            width: parent.width
            Accessible.name: qsTr("Code")
            onAccepted: {
                if (sheet.ready) {
                    sheet.desk.confirm(text);
                }
            }
        }
    }
    UText {
        objectName: "confirmProblem"
        width: parent.width
        visible: text !== ""
        text: sheet.desk.problem
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
