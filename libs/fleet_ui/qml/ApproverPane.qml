pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// One who may approve, one request that waits, or how much of the fleet's work needs a person.
Item {
    id: pane
    required property ApproversDesk desk
    Flickable {
        id: flick
        visible: pane.desk.state === ApproversDesk.Shown
        anchors.fill: parent
        contentHeight: all.height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            x: Theme.pad
            width: flick.width - 2 * x
            topPadding: 10
            spacing: 8
            ToneNote {
                objectName: "approversDoubt"
                width: parent.width
                text: pane.desk.doubt
                tone: 4
            }
            Item {
                width: parent.width
                height: title.height
                UText {
                    id: title
                    objectName: "approverName"
                    width: Math.min(implicitWidth, parent.width - 34)
                    text: pane.desk.name
                    font.pixelSize: Theme.title
                    font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                UInfo {
                    visible: pane.desk.kind === ApproversDesk.Fleet
                    anchors {
                        left: title.right
                        leftMargin: 4
                        verticalCenter: title.verticalCenter
                    }
                    about: qsTr("how much needs a person")
                    words: qsTr("The server approves: rollouts, recalls and settings need only an admin who is signed in. Going back to an older version, scripts, terminals and new software need a person's key. Two people: what runs code needs two keys, and terminals and remote desktop are off, because they need only one person. People only: the server approves nothing.")
                }
            }
            UBadge {
                objectName: "approverState"
                visible: text !== ""
                text: pane.desk.about
                tone: pane.desk.aboutTone
            }
            UText {
                objectName: "approverAdvice"
                width: parent.width
                visible: text !== ""
                text: pane.desk.advice
            }
            Column {
                x: -Theme.pad
                width: flick.width
                visible: facts.count > 0
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Repeater {
                    id: facts
                    model: pane.desk.facts
                    UFact {
                        required name
                        required value
                        objectName: "fact-" + name
                    }
                }
            }
            Repeater {
                model: pane.desk.late
                Item {
                    id: one
                    required property string key
                    required property string name
                    required property string line
                    width: parent?.width ?? 0
                    height: open.height + 2
                    UButton {
                        id: open
                        objectName: "late-" + one.key
                        x: -7
                        width: Math.min(implicitWidth, parent.width * 0.5)
                        kind: "quiet"
                        text: one.name
                        Accessible.name: qsTr("Show %1").arg(one.name)
                        onClicked: pane.desk.openMachine(one.key)
                    }
                    UText {
                        anchors {
                            left: open.right
                            leftMargin: 6
                            right: parent.right
                            verticalCenter: open.verticalCenter
                        }
                        text: one.line
                        color: Theme.muted
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                    }
                }
            }
            UText {
                objectName: "moreLate"
                width: parent.width
                visible: text !== ""
                text: pane.desk.moreLate
                color: Theme.muted
            }
            UText {
                objectName: "approversWhyNot"
                width: parent.width
                visible: (pane.desk.kind === ApproversDesk.Request || pane.desk.kind === ApproversDesk.Approver) && text !== ""
                text: pane.desk.whyNot
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Row {
                visible: pane.desk.kind === ApproversDesk.Request
                spacing: 8
                UButton {
                    objectName: "grant"
                    kind: "main"
                    text: pane.desk.grantText
                    enabled: why === ""
                    why: pane.desk.whyNotGrant
                    onClicked: pane.desk.grant()
                }
                UButton {
                    objectName: "turnDown"
                    text: qsTr("Deny")
                    Accessible.name: qsTr("Deny the request of %1").arg(pane.desk.name)
                    onClicked: pane.desk.turnDown()
                }
            }
            Flow {
                visible: pane.desk.kind === ApproversDesk.Approver
                width: parent.width
                spacing: 8
                UButton {
                    objectName: "changeRights"
                    text: qsTr("Rights…")
                    Accessible.name: qsTr("Rights of %1").arg(pane.desk.name)
                    enabled: why === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.changeRights()
                }
                UButton {
                    objectName: "dropOld"
                    text: qsTr("End old certificate…")
                    enabled: why === ""
                    why: pane.desk.whyNotDrop
                    onClicked: pane.desk.dropOld()
                }
                UButton {
                    objectName: "revoke"
                    text: qsTr("Revoke…")
                    Accessible.name: qsTr("Revoke %1").arg(pane.desk.name)
                    enabled: why === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.revoke()
                }
            }
            UText {
                objectName: "whyNotDrop"
                width: parent.width
                visible: pane.desk.kind === ApproversDesk.Approver && pane.desk.whyNot === "" && text !== ""
                text: pane.desk.whyNotDrop
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Column {
                visible: pane.desk.kind === ApproversDesk.Fleet
                width: parent.width
                spacing: 8
                Column {
                    width: parent.width
                    Repeater {
                        model: pane.desk.modes
                        URadio {
                            required property int index
                            required property string modelData
                            objectName: "mode" + index
                            width: parent.width
                            text: modelData
                            enabled: pane.desk.whyNot === ""
                            checked: pane.desk.mode === index
                            onClicked: pane.desk.mode = index
                        }
                    }
                }
                UText {
                    objectName: "oneByOne"
                    visible: pane.desk.mode < 0
                    width: parent.width
                    text: qsTr("Set one by one")
                    color: Theme.muted
                }
                WhyRow {
                    name: "changeMode"
                    kind: "main"
                    width: parent.width
                    text: qsTr("Change…")
                    why: pane.desk.whyNotMode
                    onClicked: pane.desk.changeMode()
                }
                GroupHeading {
                    x: -Theme.pad
                    text: qsTr("This server")
                }
                UText {
                    objectName: "serverText"
                    width: parent.width
                    text: pane.desk.serverText
                }
                USelectable {
                    objectName: "serverKey"
                    visible: text !== ""
                    width: parent.width
                    text: pane.desk.serverKey
                    font.family: Theme.mono
                    font.pixelSize: Theme.small
                    color: Theme.muted
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: qsTr("Fingerprint of the server's key: %1").arg(text)
                }
                UButton {
                    objectName: "replaceServer"
                    visible: pane.desk.serverApproves
                    text: qsTr("Replace this server's key…")
                    onClicked: pane.desk.askNewName()
                }
                Item {
                    width: parent.width
                    height: automation.height
                    GroupHeading {
                        id: automation
                        x: -Theme.pad
                        text: qsTr("Commands without a person")
                    }
                    UInfo {
                        anchors {
                            left: automation.right
                            leftMargin: 4
                            verticalCenter: automation.verticalCenter
                            verticalCenterOffset: 3
                        }
                        about: qsTr("commands without a person")
                        words: qsTr("This server approves commands by itself, for AI clients whose access key allows it. It reaches only the machines and actions its account was granted, and only machines whose owner turned on automation. Whoever breaks into the server can do the same. The server can read these scripts and what they print.")
                    }
                }
                UText {
                    objectName: "automationText"
                    width: parent.width
                    text: pane.desk.automationText
                }
                USelectable {
                    objectName: "automationKey"
                    visible: text !== ""
                    width: parent.width
                    text: pane.desk.automationKey
                    font.family: Theme.mono
                    font.pixelSize: Theme.small
                    color: Theme.muted
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: qsTr("Fingerprint of automation's key: %1").arg(text)
                }
                Flow {
                    visible: pane.desk.automates
                    width: parent.width
                    spacing: 8
                    UButton {
                        objectName: "stopAutomation"
                        visible: !pane.desk.automationStopped
                        text: qsTr("Stop automation")
                        onClicked: pane.desk.stopAutomation()
                    }
                    UButton {
                        objectName: "resumeAutomation"
                        visible: pane.desk.automationStopped
                        text: qsTr("Turn on again")
                        enabled: why === ""
                        why: pane.desk.whyNotResume
                        onClicked: pane.desk.resumeAutomation()
                    }
                    UButton {
                        objectName: "replaceAutomation"
                        text: qsTr("Replace automation's key…")
                        onClicked: pane.desk.askNewAutomationName()
                    }
                }
                UText {
                    objectName: "whyNotResume"
                    width: parent.width
                    visible: pane.desk.automationStopped && text !== ""
                    text: pane.desk.whyNotResume
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
            }
        }
    }
}
