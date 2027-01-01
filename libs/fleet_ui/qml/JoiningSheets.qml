pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// What Joining asks: a new code, a fingerprint to compare, names to look at.
Item {
    id: sheets
    required property JoiningDesk desk
    signal keysAsked(string key)
    readonly property JoinCodeForm form: desk.form
    readonly property real most: (T.Overlay.overlay?.width ?? 600) - 40
    USheet {
        id: ask
        objectName: "codeSheet"
        readonly property bool made: sheets.form.code !== ""
        title: qsTr("New code")
        width: Math.min(520, sheets.most)
        stays: true
        bare: made
        verb: qsTr("Make code")
        ready: sheets.form.whyNot === ""
        why: sheets.form.missing === "" ? sheets.form.whyNot : ""   // said above
        first: codeName
        onSubmitted: sheets.form.make()
        onClosed: sheets.form.close()
        onMadeChanged: {
            if (made) {
                Qt.callLater(() => copy.forceActiveFocus(Qt.TabFocusReason));
            }
        }
        Connections {
            target: sheets.form
            function onAsked(): void {
                ask.open();
            }
            function onFinished(): void {
                ask.close();
            }
        }
        Column {
            visible: !ask.made
            width: parent.width
            spacing: 8
            Row {
                visible: sheets.form.missing !== ""
                width: parent.width
                spacing: 8
                ToneNote {
                    objectName: "codeMissing"
                    width: parent.width - fix.width - 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: sheets.form.missing
                    tone: 4
                }
                UButton {
                    id: fix
                    objectName: "codeFix"
                    text: qsTr("Keys")
                    onClicked: {
                        const where = sheets.form.fixedIn;
                        ask.close();
                        sheets.keysAsked(where);
                    }
                }
            }
            FormField {
                width: parent.width
                label: qsTr("Name")
                problem: sheets.form.nameProblem
                UField {
                    id: codeName
                    objectName: "codeName"
                    width: parent.width
                    text: sheets.form.name
                    placeholderText: qsTr("Office laptops")
                    wrong: sheets.form.nameProblem !== ""
                    Accessible.name: qsTr("Name")
                    onTextEdited: sheets.form.name = text
                }
            }
            Row {
                width: parent.width
                spacing: 8
                FormField {
                    width: (parent.width - 8) / 2
                    label: qsTr("Machines")
                    problem: sheets.form.usesProblem
                    UField {
                        objectName: "codeUses"
                        width: parent.width
                        text: sheets.form.uses
                        enabled: !sheets.form.old
                        wrong: sheets.form.usesProblem !== ""
                        Accessible.name: qsTr("For how many machines")
                        onTextEdited: sheets.form.uses = text
                    }
                }
                FormField {
                    width: (parent.width - 8) / 2
                    label: qsTr("Days")
                    problem: sheets.form.daysProblem
                    UField {
                        objectName: "codeDays"
                        width: parent.width
                        text: sheets.form.days
                        wrong: sheets.form.daysProblem !== ""
                        Accessible.name: qsTr("For how many days")
                        onTextEdited: sheets.form.days = text
                    }
                }
            }
            Row {
                width: parent.width
                UCheck {
                    objectName: "codeOld"
                    width: parent.width - 28
                    text: qsTr("Old system")
                    hint: sheets.form.whyNotOld
                    on: sheets.form.old
                    enabled: sheets.form.whyNotOld === ""
                    onClicked: sheets.form.old = !sheets.form.old
                }
                UInfo {
                    about: qsTr("old systems")
                    article: "old-computers"
                    words: qsTr("Windows 3.1 to 8.1, System 6 to Mac OS 9 and Mac OS X up to 10.15. Their key is made from the code, so each code is for one machine.")
                }
            }
            Row {
                visible: sheets.form.serverNote !== ""
                width: parent.width
                spacing: 8
                ToneNote {
                    objectName: "codeServer"
                    width: parent.width - grant.width - 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: sheets.form.serverNote
                    tone: 4
                }
                UButton {
                    id: grant
                    objectName: "codeGrant"
                    text: qsTr("Grant it…")
                    onClicked: {
                        const where = sheets.form.serverKey;
                        ask.close();
                        sheets.keysAsked(where);
                    }
                }
            }
            UText {
                objectName: "codeRefused"
                width: parent.width
                visible: text !== ""
                text: sheets.form.refused
                color: Theme.tones[5]
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
        Column {
            visible: ask.made
            width: parent.width
            spacing: 8
            ToneNote {
                width: parent.width
                text: qsTr("Shown only once.")
                tone: 4
            }
            FormField {
                width: parent.width
                label: qsTr("Code")
                USelectable {
                    objectName: "code"
                    width: parent.width
                    text: sheets.form.code
                    font.family: Theme.mono
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: qsTr("The code")
                }
            }
            FormField {
                visible: sheets.form.command !== ""
                width: parent.width
                label: qsTr("On a machine on the server's network")
                USelectable {
                    objectName: "command"
                    width: parent.width
                    text: sheets.form.command
                    font.family: Theme.mono
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: qsTr("The command for the machine")
                }
            }
            FormField {
                visible: sheets.form.farCommand !== ""
                width: parent.width
                label: qsTr("Elsewhere, with the root certificate as root.pem")
                USelectable {
                    objectName: "farCommand"
                    width: parent.width
                    text: sheets.form.farCommand
                    font.family: Theme.mono
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: qsTr("The command for a machine on another network")
                }
            }
            Flow {
                width: parent.width
                spacing: 8
                UButton {
                    id: copy
                    objectName: "copyCode"
                    text: qsTr("Copy code")
                    onClicked: sheets.form.copyCode()
                }
                UButton {
                    objectName: "copyCommand"
                    visible: sheets.form.command !== ""
                    text: qsTr("Copy command")
                    onClicked: sheets.form.copyCommand()
                }
                UButton {
                    objectName: "saveCode"
                    text: qsTr("Save settings file…")
                    enabled: sheets.form.whyNotSave === ""
                    why: sheets.form.whyNotSave
                    onClicked: sheets.form.saveFile()
                }
                UButton {
                    objectName: "codeDone"
                    kind: "main"
                    text: qsTr("Done")
                    onClicked: ask.close()
                }
            }
            UText {
                objectName: "codeNote"
                width: parent.width
                visible: text !== ""
                text: sheets.form.note !== "" ? sheets.form.note : sheets.form.whyNotSave
                color: sheets.form.noteBad ? Theme.tones[5] : Theme.muted
                font.pixelSize: Theme.small
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
    USheet {
        id: compare
        objectName: "vouchSheet"
        title: qsTr("Vouch for %1").arg(sheets.desk.askedName)
        width: Math.min(620, sheets.most)
        stays: true
        verb: qsTr("Vouch")
        ready: sheets.desk.same
        why: sheets.desk.givenProblem === "" ? qsTr("Compare all of it.") : ""
        first: given
        onSubmitted: sheets.desk.vouchAsked()
        onClosed: sheets.desk.closeAsked()
        Connections {
            target: sheets.desk
            function onVouchWanted(): void {
                compare.open();
            }
            function onVouchDone(): void {
                compare.close();
            }
        }
        FormField {
            width: parent.width
            label: qsTr("Key the server has")
            UText {
                objectName: "askedPrint"
                width: parent.width
                text: sheets.desk.askedPrint
                font.family: Theme.mono
                wrapMode: Text.WrapAnywhere
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Fingerprint of the key the server has: %1").arg(text)
            }
        }
        FormField {
            width: parent.width
            label: sheets.desk.fingerprintLabel
            problem: sheets.desk.givenProblem
            UField {
                id: given
                objectName: "givenPrint"
                width: parent.width
                text: sheets.desk.given
                font.family: Theme.mono
                wrong: sheets.desk.givenProblem !== ""
                Accessible.name: sheets.desk.fingerprintLabel
                onTextEdited: sheets.desk.given = text
            }
        }
    }
    USheet {
        id: named
        objectName: "namesSheet"
        title: sheets.desk.namesTitle
        words: qsTr("Only if you know these names are right. A hacked fleet server could have swapped them.")
        width: Math.min(520, sheets.most)
        stays: true
        verb: sheets.desk.namesVerb
        ready: sheets.desk.names.count > 0
        why: qsTr("Tick a machine.")
        onSubmitted: sheets.desk.vouchTicked()
        onClosed: sheets.desk.closeNames()
        Connections {
            target: sheets.desk
            function onNamesWanted(): void {
                named.open();
            }
            function onNamesDone(): void {
                named.close();
            }
        }
        PickList {
            objectName: "names"
            width: parent.width
            adds: false
            tall: 220
            label: qsTr("Machines")
            model: sheets.desk.names
        }
    }
}
