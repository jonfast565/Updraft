import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// The token the fleet server reads private releases on GitHub with.
Column {
    id: page
    required property GitHubTokenForm form
    UFact {
        objectName: "serverGitHub"
        name: qsTr("GitHub token")
        value: page.form.line
    }
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 12
        spacing: 6
        Row {
            spacing: 8
            UButton {
                objectName: "changeGitHubToken"
                text: page.form.there ? qsTr("Replace…") : qsTr("Set token…")
                Accessible.name: page.form.there ? qsTr("Replace the GitHub token") : qsTr("Set the GitHub token")
                enabled: why === "" && !page.form.busy
                why: page.form.whyNot
                onClicked: page.form.begin()
            }
            UButton {
                objectName: "removeGitHubToken"
                visible: page.form.there
                kind: "quiet"
                text: qsTr("Remove…")
                Accessible.name: qsTr("Remove the GitHub token")
                enabled: why === "" && !page.form.busy
                why: page.form.whyNot
                onClicked: page.form.remove()
            }
            UInfo {
                about: qsTr("the GitHub token")
                article: "github-releases"
                words: qsTr("The fleet server uses it to fetch releases of packages that come from GitHub. Public repositories work without one, private ones don't. Once saved it is not shown again, only replaced or removed.")
            }
        }
        UText {
            objectName: "whyNotGitHubToken"
            width: parent.width
            visible: text !== ""
            text: page.form.whyNot
            color: Theme.muted
            font.pixelSize: Theme.small
        }
    }
}
