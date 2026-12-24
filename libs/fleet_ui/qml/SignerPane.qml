pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// One who may sign, one request that waits, or how much of the fleet's work needs a person.
Item {
    id: pane
    required property SignersDesk desk
    Flickable {
        id: flick
        visible: pane.desk.state === SignersDesk.Shown || pane.desk.state === SignersDesk.NoMatch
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
            ToneNote { objectName: "signersDoubt"; width: parent.width; text: pane.desk.doubt; tone: 4 }
            Item {
                width: parent.width
                height: title.height
                UText { id: title; objectName: "signerName"; width: Math.min(implicitWidth, parent.width - 34); text: pane.desk.name; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
                UInfo {
                    visible: pane.desk.kind === SignersDesk.Fleet
                    anchors { left: title.right; leftMargin: 4; verticalCenter: title.verticalCenter }
                    about: qsTr("how much needs a person")
                    words: qsTr("The server signs: rollouts, recalls and settings need only a sign-in with a second factor. Scripts, terminals and new software need a person's key. Two people: what runs code needs two keys, and terminals and remote desktop are off, because one person could do all of it there. People only: the server signs nothing.")
                }
            }
            UBadge { objectName: "signerState"; visible: text !== ""; text: pane.desk.about; tone: pane.desk.aboutTone }
            UText { objectName: "signerAdvice"; width: parent.width; visible: text !== ""; text: pane.desk.advice }
            Column {
                x: -Theme.pad
                width: flick.width
                visible: facts.count > 0
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                Repeater { id: facts; model: pane.desk.facts; UFact { required name; required value; objectName: "fact-" + name } }
            }
            UText { objectName: "signersWhyNot"; width: parent.width; visible: pane.desk.kind !== SignersDesk.Fleet && text !== ""; text: pane.desk.whyNot; color: Theme.muted; font.pixelSize: Theme.small }
            Row {
                visible: pane.desk.kind === SignersDesk.Request
                spacing: 8
                UButton { objectName: "grant"; kind: "main"; text: pane.desk.grantText; enabled: why === ""; why: pane.desk.whyNotGrant; onClicked: pane.desk.grant() }
                UButton { objectName: "turnDown"; text: qsTr("Turn down"); Accessible.name: qsTr("Turn down the request of %1").arg(pane.desk.name); onClicked: pane.desk.turnDown() }
            }
            Flow {
                visible: pane.desk.kind === SignersDesk.Signer
                width: parent.width
                spacing: 8
                UButton { objectName: "changeRights"; text: qsTr("Rights…"); Accessible.name: qsTr("Rights of %1").arg(pane.desk.name); enabled: why === ""; why: pane.desk.whyNot; onClicked: pane.desk.changeRights() }
                UButton { objectName: "dropOld"; text: qsTr("End old certificate…"); enabled: why === ""; why: pane.desk.whyNotDrop; onClicked: pane.desk.dropOld() }
                UButton { objectName: "revoke"; text: qsTr("Revoke…"); Accessible.name: qsTr("Revoke %1").arg(pane.desk.name); enabled: why === ""; why: pane.desk.whyNot; onClicked: pane.desk.revoke() }
            }
            UText { objectName: "whyNotDrop"; width: parent.width; visible: pane.desk.kind === SignersDesk.Signer && pane.desk.whyNot === "" && text !== ""; text: pane.desk.whyNotDrop; color: Theme.muted; font.pixelSize: Theme.small }
            Column {
                visible: pane.desk.kind === SignersDesk.Fleet
                width: parent.width
                spacing: 8
                Column {
                    width: parent.width
                    Repeater {
                        model: pane.desk.modes
                        URadio { required property int index; required property string modelData; objectName: "mode" + index; width: parent.width; text: modelData; enabled: pane.desk.whyNot === ""; checked: pane.desk.mode === index; onClicked: pane.desk.mode = index }
                    }
                }
                UText { objectName: "oneByOne"; visible: pane.desk.mode < 0; width: parent.width; text: qsTr("Set one by one"); color: Theme.muted }
                WhyRow { name: "changeMode"; kind: "main"; width: parent.width; text: qsTr("Change…"); why: pane.desk.whyNotMode; onClicked: pane.desk.changeMode() }
                GroupHeading { x: -Theme.pad; text: qsTr("This server") }
                UText { objectName: "serverText"; width: parent.width; text: pane.desk.serverText }
                USelectable { objectName: "serverKey"; visible: text !== ""; width: parent.width; text: pane.desk.serverKey; font.family: Theme.mono; font.pixelSize: Theme.small; color: Theme.muted; wrapMode: TextEdit.WrapAnywhere; Accessible.name: qsTr("Fingerprint of the server's key: %1").arg(text) }
                UButton { objectName: "replaceServer"; visible: pane.desk.serverSigns; text: qsTr("Replace this server's key…"); onClicked: pane.desk.askNewName() }
                GroupHeading { x: -Theme.pad; text: qsTr("Root on another computer") }
                Flow {
                    width: parent.width
                    spacing: 8
                    UButton { objectName: "saveRequests"; text: qsTr("Save requests…"); onClicked: pane.desk.saveRequests() }
                    UButton { objectName: "openAnswer"; text: qsTr("Open its answer…"); onClicked: pane.desk.openAnswer() }
                    UInfo { about: qsTr("a root on another computer"); words: qsTr("For a root key on another computer: save the requests here, renew them there with updraftctl, and open what it made.") }
                }
            }
        }
    }
}
