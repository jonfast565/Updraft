pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// The main key: the certificate this computer goes by, whether the key is kept here, and who may approve.
Column {
    id: page
    required property FleetDesk desk
    required property SavedRoot root
    required property ApproversDesk approvers
    required property bool admin   // sees them in the list
    UFact {
        objectName: "fleetName"
        visible: page.desk.known
        name: qsTr("Fleet")
        value: page.desk.fleet
    }
    UFact {
        visible: page.desk.known
        name: qsTr("Root certificate until")
        value: page.desk.until
    }
    UFact {
        objectName: "trustFile"
        visible: page.desk.file !== ""
        name: qsTr("Trust file")
        value: page.desk.file
    }
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        SavedRootNote {
            visible: page.root.text !== "" || page.root.problem !== ""
            width: parent.width
            root: page.root
        }
        Column {
            visible: page.desk.known
            width: parent.width
            spacing: 3
            UText {
                text: qsTr("Fingerprint of the root certificate")
                color: Theme.muted
            }
            USelectable {
                objectName: "rootPrint"
                width: parent.width
                text: page.desk.print
                font.family: Theme.mono
                font.pixelSize: Theme.small
                Accessible.name: qsTr("Fingerprint of the root certificate: %1").arg(text)
            }
        }
        UText {
            objectName: "fleetWords"
            width: parent.width
            visible: text !== ""
            text: page.desk.words
        }
        ToneNote {
            objectName: "fleetTrouble"
            width: parent.width
            text: page.desk.trouble
            tone: 5
        }
        Row {
            spacing: 4
            UButton {
                objectName: "chooseRoot"
                kind: page.desk.known ? "plain" : "main"
                text: qsTr("Choose root certificate…")
                onClicked: page.desk.choose()
            }
            UInfo {
                about: qsTr("the root certificate")
                article: "set-up-a-fleet"
                words: qsTr("The file every machine is set up with. It approves the list of accounts and what each may do. Get it from whoever set the fleet up, not from the server.")
            }
        }
        ToneNote {
            objectName: "rootProblem"
            width: parent.width
            text: page.desk.problem
            tone: 5
        }
        ToneNote {
            objectName: "rootSaid"
            width: parent.width
            text: page.desk.said
            tone: 2
        }
        GroupHeading {
            visible: page.admin
            x: -Theme.pad
            text: qsTr("Main key on another computer")
        }
        Flow {
            visible: page.admin
            width: parent.width
            spacing: 8
            UButton {
                objectName: "saveRequests"
                text: qsTr("Save requests…")
                onClicked: page.approvers.saveRequests()
            }
            UButton {
                objectName: "openAnswer"
                text: qsTr("Open its answer…")
                onClicked: page.approvers.openAnswer()
            }
            UInfo {
                about: qsTr("a main key on another computer")
                words: qsTr("Certificates are renewed with the main key. When that is on another computer: save the requests here as a file, take it there, run updraftctl cert renew --round FILE --out ANSWER, and open that answer here. The main key never leaves its computer.")
            }
        }
    }
    Column {
        width: parent.width
        visible: page.desk.file !== "" && !page.admin
        topPadding: 6
        Row {
            GroupHeading {
                id: who
                text: qsTr("Accounts that may approve")
            }
            UInfo {
                anchors {
                    verticalCenter: who.verticalCenter
                    verticalCenterOffset: 3
                }
                about: qsTr("every command")
                article: "two-people"
                words: qsTr("Every command: %1.").arg(page.desk.commands)
            }
        }
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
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
                        UText {
                            id: called
                            width: parent.width - when.implicitWidth - 12
                            text: account.name
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                            Accessible.ignored: true
                        }
                        UText {
                            id: when
                            anchors {
                                right: parent.right
                                baseline: called.baseline
                            }
                            text: account.about
                            color: Theme.tones[account.tone]
                            font.pixelSize: Theme.small
                            wrapMode: Text.NoWrap
                            Accessible.ignored: true
                        }
                    }
                    UText {
                        width: parent.width
                        text: account.may
                        color: Theme.muted
                        font.pixelSize: Theme.small
                        Accessible.ignored: true
                    }
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }
        }
    }
}
