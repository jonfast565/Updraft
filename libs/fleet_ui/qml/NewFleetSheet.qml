pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// A new fleet on this computer: one page to fill in, and one at the end, which also recommends a second factor.
USheet {
    id: sheet
    required property NewFleetDesk desk
    readonly property bool form: desk.step === NewFleetDesk.Form
    readonly property bool working: desk.step === NewFleetDesk.Working
    readonly property bool there: desk.step === NewFleetDesk.Ready
    readonly property bool here: desk.whyNotHere === ""
    // The passwords are no properties of the desk, so what is asked about them is asked again whenever one of its own changes.
    readonly property var filled: [desk.fleet, desk.user, desk.person, desk.host, desk.certificate, desk.certificateKey, desk.open, desk.replaceIt, desk.replaces, desk.whyNotHere]
    readonly property string whyNot: working ? desk.doing : form && filled ? desk.whyNot(password.text, again.text) : ""
    readonly property string passwordProblem: filled ? desk.passwordProblem(password.text) : ""
    objectName: "newFleetSheet"
    title: there ? qsTr("Your fleet is ready") : qsTr("Set up a fleet")
    words: there ? desk.address : qsTr("A fleet server on this computer, with you as its admin.")
    width: Math.min(460, (T.Overlay.overlay?.width ?? 500) - 40)
    stays: true
    bare: there
    verb: working ? qsTr("Setting up") : qsTr("Set up")
    ready: form && whyNot === ""
    why: whyNot
    first: there ? copy : fleet
    closePolicy: working ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape
    function wipe(): void {
        password.text = "";
        again.text = "";
    }
    function submit(): void {
        if (ready) {
            desk.make(password.text, again.text);
        }
    }
    onSubmitted: submit()
    onClosed: {
        wipe();
        desk.close();
    }
    Connections {
        target: sheet.desk
        function onAsked(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }

    ToneNote {
        objectName: "newFleetNotHere"
        width: parent.width
        text: sheet.there ? "" : sheet.desk.whyNotHere
        tone: 4
    }
    FormField {
        width: parent.width
        visible: !sheet.there && sheet.here
        label: qsTr("Fleet")
        problem: sheet.desk.fleetProblem
        UField {
            id: fleet
            objectName: "fleetNameField"
            width: parent.width
            enabled: sheet.form
            text: sheet.desk.fleet
            placeholderText: qsTr("Example Ltd")
            wrong: sheet.desk.fleetProblem !== ""
            Accessible.name: qsTr("Fleet")
            onTextEdited: sheet.desk.fleet = text
            onAccepted: user.forceActiveFocus(Qt.TabFocusReason)
        }
    }
    Row {
        width: parent.width
        visible: !sheet.there && sheet.here
        spacing: 8
        FormField {
            width: (parent.width - 8) / 2
            label: qsTr("User name")
            problem: sheet.desk.userProblem
            UField {
                id: user
                objectName: "newUser"
                width: parent.width
                enabled: sheet.form
                text: sheet.desk.user
                placeholderText: "alex"
                wrong: sheet.desk.userProblem !== ""
                Accessible.name: qsTr("User name")
                onTextEdited: sheet.desk.user = text
                onAccepted: person.forceActiveFocus(Qt.TabFocusReason)
            }
        }
        FormField {
            width: (parent.width - 8) / 2
            label: qsTr("Your name")
            problem: sheet.desk.personProblem
            UField {
                id: person
                objectName: "newPerson"
                width: parent.width
                enabled: sheet.form
                text: sheet.desk.person
                placeholderText: qsTr("Optional")
                wrong: sheet.desk.personProblem !== ""
                Accessible.name: qsTr("Your name")
                onTextEdited: sheet.desk.person = text
                onAccepted: password.forceActiveFocus(Qt.TabFocusReason)
            }
        }
    }
    FormField {
        width: parent.width
        visible: !sheet.there && sheet.here
        label: qsTr("Password")
        problem: sheet.passwordProblem
        hint: qsTr("At least 12 characters; a few words are fine.")
        UField {
            id: password
            objectName: "firstPassword"
            width: parent.width
            enabled: sheet.form
            echoMode: TextInput.Password
            wrong: sheet.passwordProblem !== ""
            Accessible.name: qsTr("Password")
            onAccepted: again.forceActiveFocus(Qt.TabFocusReason)
        }
    }
    FormField {
        width: parent.width
        visible: !sheet.there && sheet.here
        label: qsTr("Again")
        problem: again.text !== "" && again.text !== password.text ? qsTr("The two passwords are not the same.") : ""
        UField {
            id: again
            objectName: "firstPasswordAgain"
            width: parent.width
            enabled: sheet.form
            echoMode: TextInput.Password
            wrong: text !== "" && text !== password.text
            Accessible.name: qsTr("Password again")
            onAccepted: sheet.submit()
        }
    }
    Item {
        width: parent.width
        height: others.height
        visible: !sheet.there && sheet.here
        UCheck {
            id: others
            objectName: "openToOthers"
            width: parent.width - 32
            enabled: sheet.form
            text: qsTr("Other computers can join")
            on: sheet.desk.open
            onClicked: sheet.desk.open = !sheet.desk.open
        }
        UInfo {
            anchors {
                right: parent.right
                verticalCenter: others.verticalCenter
            }
            about: qsTr("other computers")
            words: qsTr("They reach the server at this address, and find it again on this network when the address changes. Without this, only this computer can join.")
        }
    }
    FormField {
        width: parent.width
        visible: others.visible && sheet.desk.open
        label: qsTr("Address of this computer")
        problem: sheet.desk.hostProblem
        SuggestField {
            objectName: "newHost"
            width: parent.width
            enabled: sheet.form
            name: qsTr("Address of this computer")
            placeholder: "fleet.example.com"
            options: sheet.desk.hosts
            text: sheet.desk.host
            wrong: sheet.desk.hostProblem !== ""
            onEdited: text => sheet.desk.host = text
        }
    }
    component Chosen: FormField {
        id: chosen
        property string file
        property string button
        property string called
        signal wanted
        width: parent.width
        visible: others.visible && sheet.desk.open
        Item {
            width: parent.width
            height: Theme.control
            UText {
                width: parent.width - pick.width - 8
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideMiddle
                wrapMode: Text.NoWrap
                text: chosen.file !== "" ? chosen.file : qsTr("None chosen")
                color: chosen.file !== "" ? Theme.ink : Theme.muted
            }
            UButton {
                id: pick
                objectName: chosen.button
                anchors.right: parent.right
                enabled: sheet.form
                text: qsTr("Choose…")
                Accessible.name: chosen.called
                onClicked: chosen.wanted()
            }
        }
    }
    Row {
        visible: others.visible && sheet.desk.open
        UText {
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Optional, for computers on other networks:")
            color: Theme.muted
        }
        UInfo {
            about: qsTr("the certificate")
            words: qsTr("Without one, the server makes its own, and the fleet's main key vouches for it. Only computers on this network can join then. With a certificate for a public name, computers anywhere can.")
        }
    }
    Chosen {
        label: qsTr("Certificate")
        problem: sheet.desk.certificateProblem
        file: sheet.desk.certificate
        button: "chooseTls"
        called: qsTr("Choose the certificate")
        onWanted: sheet.desk.chooseCertificate()
    }
    Chosen {
        label: qsTr("Its private key")
        problem: sheet.desk.keyProblem
        file: sheet.desk.certificateKey
        button: "chooseTlsKey"
        called: qsTr("Choose the certificate's private key")
        onWanted: sheet.desk.chooseKey()
    }
    ToneNote {
        objectName: "replacesWarning"
        width: parent.width
        text: sheet.there || sheet.desk.replaces === "" || !sheet.here ? "" : qsTr("This computer works for “%1” now. Your approval key for it stays saved, but approves nothing there any more.").arg(sheet.desk.replaces)
        tone: 4
    }
    UCheck {
        objectName: "replaceIt"
        visible: !sheet.there && sheet.here && sheet.desk.replaces !== ""
        width: parent.width
        enabled: sheet.form
        text: qsTr("Work for the new fleet instead")
        on: sheet.desk.replaceIt
        onClicked: sheet.desk.replaceIt = !sheet.desk.replaceIt
    }
    ToneNote {
        objectName: "newFleetProblem"
        width: parent.width
        text: sheet.desk.problem
        tone: 5
    }

    ToneNote {
        objectName: "rootAdvice"
        width: parent.width
        text: !sheet.there ? "" : sheet.desk.copy !== "" ? qsTr("Copied to %1 and read back. Keep it somewhere that is not always connected: this computer forgets the key after 30 days.").arg(sheet.desk.copy) : qsTr("The fleet's main key is only on this computer. Without it nobody can be added or renewed, so keep a copy elsewhere.")
        tone: sheet.desk.copy !== "" ? 2 : 4
    }
    Row {
        visible: sheet.there
        spacing: 4
        UButton {
            id: copy
            objectName: "copyRoot"
            kind: sheet.desk.copy === "" ? "main" : "plain"
            text: qsTr("Save a copy…")
            Accessible.name: qsTr("Save a copy of the main key")
            onClicked: sheet.desk.saveCopy()
        }
        UInfo {
            about: qsTr("the main key")
            article: "lost-or-stolen-key"
            words: qsTr("It decides who may approve for the fleet. Whoever has it decides everything, so the copy belongs on a medium in a safe place.")
        }
    }
    Row {
        visible: sheet.there && !sheet.desk.secondFactor
        spacing: 4
        UButton {
            objectName: "addFactor"
            text: qsTr("Set up second factor…")
            onClicked: sheet.desk.setUpFactor()
        }
        UInfo {
            about: qsTr("the second factor")
            article: "second-factor"
            words: qsTr("A code from an app on your phone, so that a stolen password is not enough. The server approves settings, versions and software for you only with one. You can do it later under My account.")
        }
    }
    ToneNote {
        objectName: "copyProblem"
        width: parent.width
        text: sheet.there ? sheet.desk.copyProblem : ""
        tone: 5
    }
    Item {
        visible: sheet.there
        width: parent.width
        height: Theme.control
        Row {
            anchors.right: parent.right
            spacing: 8
            UButton {
                objectName: "newFleetClose"
                text: qsTr("Close")
                onClicked: sheet.close()
            }
            UButton {
                objectName: "firstMachine"
                kind: sheet.desk.copy === "" ? "plain" : "main"
                text: qsTr("Add a machine…")
                onClicked: sheet.desk.addMachine()
            }
        }
    }
}
