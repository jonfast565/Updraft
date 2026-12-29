pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The root certificate this computer goes by, and who may approve.
Column {
    id: page
    required property FleetDesk desk
    UFact { objectName: "fleetName"; visible: page.desk.known; name: qsTr("Fleet"); value: page.desk.fleet }
    UFact { visible: page.desk.known; name: qsTr("Root certificate until"); value: page.desk.until }
    UFact { objectName: "trustFile"; visible: page.desk.file !== ""; name: qsTr("Trust file"); value: page.desk.file }
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        Column {
            visible: page.desk.known
            width: parent.width
            spacing: 3
            UText { text: qsTr("Fingerprint of the root certificate"); color: Theme.muted }
            USelectable { objectName: "rootPrint"; width: parent.width; text: page.desk.print; font.family: Theme.mono; font.pixelSize: Theme.small; Accessible.name: qsTr("Fingerprint of the root certificate: %1").arg(text) }
        }
        UText { objectName: "fleetWords"; width: parent.width; visible: text !== ""; text: page.desk.words }
        ToneNote { objectName: "fleetTrouble"; width: parent.width; text: page.desk.trouble; tone: 5 }
        Row {
            spacing: 4
            UButton { objectName: "chooseRoot"; kind: page.desk.known ? "plain" : "main"; text: qsTr("Choose root certificate…"); onClicked: page.desk.choose() }
            UInfo { about: qsTr("the root certificate"); article: "set-up-a-fleet"; words: qsTr("The file every machine is set up with. It approves the list of accounts and what each may do. Get it from whoever set the fleet up, not from the server.") }
        }
        ToneNote { objectName: "rootProblem"; width: parent.width; text: page.desk.problem; tone: 5 }
        ToneNote { objectName: "rootSaid"; width: parent.width; text: page.desk.said; tone: 2 }
    }
    Column {
        width: parent.width
        visible: page.desk.file !== ""
        topPadding: 6
        Row {
            GroupHeading { id: who; text: qsTr("Accounts that may approve") }
            UInfo { anchors { verticalCenter: who.verticalCenter; verticalCenterOffset: 3 } about: qsTr("every command"); article: "two-people"; words: qsTr("Every command: %1.").arg(page.desk.commands) }
        }
        Rectangle { width: parent.width; height: 1; color: Theme.line }
        Repeater {
            model: page.desk.accounts
            Item {
                id: account
                required property string key
                required property string name
                required property string about
                required property string may
                required property int tone
                objectName: "account-" + key
                width: page.width
                height: said.height + 11
                Accessible.role: Accessible.StaticText
                Accessible.name: [name, about, may].join(", ")
                Column {
                    id: said
                    x: Theme.pad
                    y: 5
                    width: parent.width - 2 * x
                    Item {
                        width: parent.width
                        height: called.height
                        UText { id: called; width: parent.width - when.implicitWidth - 12; text: account.name; font.weight: Font.DemiBold; elide: Text.ElideRight; wrapMode: Text.NoWrap; Accessible.ignored: true }
                        UText { id: when; anchors { right: parent.right; baseline: called.baseline } text: account.about; color: Theme.tones[account.tone]; font.pixelSize: Theme.small; wrapMode: Text.NoWrap; Accessible.ignored: true }
                    }
                    UText { width: parent.width; text: account.may; color: Theme.muted; font.pixelSize: Theme.small; Accessible.ignored: true }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
            }
        }
    }
}
