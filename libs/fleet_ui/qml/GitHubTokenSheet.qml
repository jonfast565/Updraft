import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// Takes the token the fleet server reads GitHub with. It is only in its field, until it is saved or this is closed.
USheet {
    id: sheet
    required property GitHubTokenForm form
    readonly property string wrong: form.problem(token.text)
    objectName: "githubTokenSheet"
    title: qsTr("GitHub token")
    verb: qsTr("Save")
    stays: true
    ready: token.text.trim() !== "" && wrong === "" && !form.busy
    why: wrong !== "" ? qsTr("Something above is not right.") : qsTr("Type the token.")
    first: token
    onSubmitted: form.save(token.text)
    onClosed: token.clear()
    Connections {
        target: sheet.form
        function onAsked(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Token")
        problem: sheet.wrong
        info: qsTr("Make one on GitHub under Settings, Developer settings. Give it “Contents: read” for the repositories your packages come from, and nothing else. The fleet server keeps it and never shows it again.")
        article: "github-releases"
        UField {
            id: token
            objectName: "githubToken"
            width: parent.width
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            wrong: sheet.wrong !== ""
            Accessible.name: qsTr("Token")
        }
    }
    ToneNote {
        objectName: "githubTokenRefused"
        width: parent.width
        text: sheet.form.refused
        tone: 5
    }
}
