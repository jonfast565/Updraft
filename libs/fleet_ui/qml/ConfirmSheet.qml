import QtQuick
import Updraft.Style

// The code from the authenticator app, before the server approves something.
USheet {
    id: sheet
    required property ConfirmDesk desk
    property bool here: true   // the window it is in is the one that is used
    objectName: "confirmSheet"
    title: qsTr("Enter your code")
    words: qsTr("From your authenticator app, or a recovery code.")
    about: qsTr("the code")
    info: qsTr("The server approves this for you with its own key. So that a stolen password isn't enough for that, it asks for the code from your second factor first. For the next 15 minutes it doesn't ask again.")
    article: "second-factor"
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
