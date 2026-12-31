import QtQuick
import Updraft.Style

// Which fleet server this is connected to, and as whom.
Column {
    id: page
    required property ConsoleDesk desk
    UFact {
        objectName: "serverAddress"
        name: qsTr("Fleet server")
        value: page.desk.settings.address
    }
    UFact {
        objectName: "serverConnection"
        name: qsTr("Connection")
        value: page.desk.connection
        tone: page.desk.connectionTone
    }
    UFact {
        objectName: "serverAccount"
        name: qsTr("Signed in as")
        value: page.desk.account
    }
    UFact {
        visible: page.desk.configured && page.desk.settings.problem === "" && value !== ""
        name: qsTr("Changes")
        value: page.desk.line
    }
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 12
        spacing: 8
        ToneNote {
            objectName: "serverProblem"
            width: parent.width
            text: page.desk.settings.problem
            tone: 5
        }
        UButton {
            objectName: "settingsSignIn"
            kind: page.desk.configured ? "plain" : "main"
            text: page.desk.configured ? qsTr("Sign in again…") : qsTr("Sign in…")
            onClicked: page.desk.askToSignIn()
        }
        UButton {
            objectName: "settingsServers"
            text: qsTr("Fleet servers…")
            onClicked: page.desk.servers.begin()
        }
    }
}
