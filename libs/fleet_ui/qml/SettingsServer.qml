import QtQuick
import Updraft.Style

// Which fleet server this is connected to, and as whom.
Column {
    id: page
    required property ConsoleDesk desk
    readonly property GitHubTokenForm github: desk.settings.github
    UFact { objectName: "serverAddress"; name: qsTr("Fleet server"); value: page.desk.settings.address }
    UFact { objectName: "serverConnection"; name: qsTr("Connection"); value: page.desk.connection; tone: page.desk.connectionTone }
    UFact { objectName: "serverAccount"; name: qsTr("Signed in as"); value: page.desk.account }
    UFact { visible: page.desk.configured && page.desk.settings.problem === "" && value !== ""; name: qsTr("Changes"); value: page.desk.line }
    UFact { objectName: "serverGitHub"; visible: value !== ""; name: qsTr("GitHub token"); value: page.github.line }
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 12
        spacing: 8
        ToneNote { objectName: "serverProblem"; width: parent.width; text: page.desk.settings.problem; tone: 5 }
        UButton { objectName: "settingsSignIn"; kind: page.desk.configured ? "plain" : "main"; text: page.desk.configured ? qsTr("Sign in again…") : qsTr("Sign in…"); onClicked: page.desk.askToSignIn() }
        UButton { objectName: "settingsServers"; text: qsTr("Fleet servers…"); onClicked: page.desk.servers.begin() }
    }
    Column {
        x: Theme.pad
        visible: page.github.line !== ""
        width: parent.width - 2 * x
        topPadding: 12
        spacing: 6
        Row {
            spacing: 8
            UButton { objectName: "changeGitHubToken"; text: qsTr("GitHub token…"); enabled: why === "" && !page.github.busy; why: page.github.whyNot; onClicked: page.github.begin() }
            UButton { objectName: "removeGitHubToken"; visible: page.github.there; kind: "quiet"; text: qsTr("Remove…"); Accessible.name: qsTr("Remove the GitHub token"); enabled: why === "" && !page.github.busy; why: page.github.whyNot; onClicked: page.github.remove() }
            UInfo { about: qsTr("the GitHub token"); article: "github-releases"; words: qsTr("The fleet server fetches releases of packages that come from GitHub. It needs a token for private repositories only.") }
        }
        UText { objectName: "whyNotGitHubToken"; width: parent.width; visible: text !== ""; text: page.github.whyNot; color: Theme.muted; font.pixelSize: Theme.small }
    }
}
