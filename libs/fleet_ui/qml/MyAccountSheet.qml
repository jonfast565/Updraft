pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// One's own account, and one step of changing it at a time. What the server wants settled opens at that step.
USheet {
    id: sheet
    required property MyAccountDesk desk
    signal keysAsked
    readonly property int step: desk.step
    readonly property bool facts: step === MyAccountDesk.About
    readonly property bool codes: step === MyAccountDesk.Codes
    readonly property bool asksPassword: step === MyAccountDesk.Factor || step === MyAccountDesk.TurnOff || step === MyAccountDesk.NewCodes
    readonly property bool asksCode: step === MyAccountDesk.FactorKey || step === MyAccountDesk.TurnOff
    readonly property string whyNot: desk.busy ? qsTr("Waiting for the server.") : step === MyAccountDesk.Password ? desk.whyNotChange(current.text, fresh.text, again.text) : codes ? (desk.kept ? "" : qsTr("Keep the codes first.")) : asksPassword && password.text === "" ? qsTr("Enter your password.") : asksCode && digits.text.trim() === "" ? qsTr("Enter the code.") : ""
    objectName: "myAccountSheet"
    title: desk.title
    words: desk.words
    width: Math.min(facts ? 560 : 440, (T.Overlay.overlay?.width ?? 600) - 40)
    bare: facts || codes || desk.owed
    backs: !facts
    stays: true
    verb: desk.verb
    ready: whyNot === ""
    why: whyNot
    closePolicy: codes ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape   // they are shown only once
    function wipe(): void {
        for (const field of [current, fresh, again, password, digits]) {
            field.text = "";
        }
    }
    function begin(): void {
        if (visible) {
            (facts ? change : step === MyAccountDesk.Password ? current : codes ? copy : asksPassword ? password : digits).forceActiveFocus(Qt.TabFocusReason);
        }
    }
    function submit(): void {
        if (!ready) {
            return;
        }
        if (step === MyAccountDesk.Password) {
            desk.changePassword(current.text, fresh.text);
        } else if (step === MyAccountDesk.Factor) {
            desk.startFactor(password.text);
        } else if (step === MyAccountDesk.FactorKey) {
            desk.confirmFactor(digits.text);
        } else if (step === MyAccountDesk.TurnOff) {
            desk.turnOff(password.text, digits.text);
        } else if (step === MyAccountDesk.NewCodes) {
            desk.makeCodes(password.text);
        } else if (codes) {
            desk.done();
        }
    }
    onSubmitted: submit()
    onBack: desk.back()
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
        function onStepChanged(): void {
            sheet.wipe();
            Qt.callLater(sheet.begin);
        }
    }
    Column {
        visible: sheet.facts
        width: parent.width
        spacing: 8
        UText {
            objectName: "whoIAm"
            width: parent.width
            text: sheet.desk.who
            font.weight: Font.DemiBold
        }
        UText {
            objectName: "howIAm"
            width: parent.width
            text: qsTr("Role: %1. %2").arg(sheet.desk.role).arg(sheet.desk.how)
            color: Theme.muted
        }
        Flow {
            width: parent.width
            spacing: 8
            UButton {
                id: change
                objectName: "changePassword"
                text: qsTr("Change password…")
                enabled: why === ""
                why: sheet.desk.whyNotPassword
                onClicked: sheet.desk.go(MyAccountDesk.Password)
            }
            UButton {
                objectName: "changeFactor"
                text: sheet.desk.secondFactor ? qsTr("Turn off second factor…") : qsTr("Set up second factor…")
                enabled: why === ""
                why: sheet.desk.whyNotPassword
                onClicked: sheet.desk.go(sheet.desk.secondFactor ? MyAccountDesk.TurnOff : MyAccountDesk.Factor)
            }
            UButton {
                objectName: "newCodes"
                visible: sheet.desk.secondFactor
                text: qsTr("New recovery codes…")
                enabled: why === ""
                why: sheet.desk.whyNotPassword
                onClicked: sheet.desk.go(MyAccountDesk.NewCodes)
            }
            UButton {
                objectName: "accessKeys"
                text: qsTr("Access keys")
                onClicked: {
                    sheet.close();
                    sheet.keysAsked();
                }
            }
        }
        UText {
            objectName: "whyNotPassword"
            visible: text !== ""
            width: parent.width
            text: sheet.desk.whyNotPassword
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        GroupHeading {
            x: -Theme.pad
            text: qsTr("Sessions")
        }
        Flickable {
            width: parent.width
            height: Math.min(contentHeight, 150)
            contentHeight: mine.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: UScroll {}
            SessionRows {
                id: mine
                objectName: "mySessions"
                width: parent.width - 8
                inset: 0
                sessions: sheet.desk.sessions
            }
        }
        FormField {
            width: parent.width
            problem: sheet.desk.fingerprintProblem
            Column {
                width: parent.width
                spacing: 4
                Row {
                    UText {
                        height: Theme.control
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("Approval key fingerprint")
                        font.weight: Font.Medium
                    }
                    UInfo {
                        about: qsTr("the fingerprint")
                        article: "approval-key"
                        words: qsTr("It identifies the key you approve with, and is no secret: it is the SHA-256 of the public half. Colleagues see it here and can compare it with what you read out to them. It changes nothing about what you may approve.")
                    }
                }
                UField {
                    objectName: "myFingerprint"
                    width: parent.width
                    text: sheet.desk.fingerprint
                    placeholderText: qsTr("64 hex digits, or empty")
                    font.family: Theme.mono
                    font.pixelSize: Theme.small
                    wrong: sheet.desk.fingerprintProblem !== ""
                    Accessible.name: qsTr("Approval key fingerprint")
                    onTextEdited: sheet.desk.fingerprint = text
                    onAccepted: sheet.desk.save()
                }
                Row {
                    spacing: 8
                    UButton {
                        objectName: "fromSavedKey"
                        visible: sheet.desk.hasSaved()
                        text: qsTr("From my saved key")
                        onClicked: sheet.desk.fromSaved()
                    }
                    UButton {
                        objectName: "fromKeyFile"
                        text: qsTr("From key file…")
                        onClicked: sheet.desk.fromFile()
                    }
                    UButton {
                        objectName: "saveFingerprint"
                        text: qsTr("Save")
                        Accessible.name: qsTr("Save the fingerprint")
                        enabled: why === ""
                        why: sheet.desk.whyNotSave
                        onClicked: sheet.desk.save()
                    }
                    UText {
                        visible: text !== ""
                        height: Theme.control
                        verticalAlignment: Text.AlignVCenter
                        text: sheet.desk.whyNotSave
                        color: Theme.muted
                        font.pixelSize: Theme.small
                    }
                }
            }
        }
    }
    FormField {
        visible: sheet.step === MyAccountDesk.Password
        width: parent.width
        label: qsTr("Current password")
        UField {
            id: current
            objectName: "currentPassword"
            width: parent.width
            echoMode: TextInput.Password
            Accessible.name: qsTr("Current password")
            onAccepted: fresh.forceActiveFocus(Qt.TabFocusReason)
        }
    }
    FormField {
        visible: sheet.step === MyAccountDesk.Password
        width: parent.width
        label: qsTr("New password")
        problem: sheet.desk.passwordProblem(fresh.text)
        hint: qsTr("At least 12 characters")
        UField {
            id: fresh
            objectName: "newPassword"
            width: parent.width
            echoMode: TextInput.Password
            wrong: sheet.desk.passwordProblem(text) !== ""
            Accessible.name: qsTr("New password")
            onAccepted: again.forceActiveFocus(Qt.TabFocusReason)
        }
    }
    FormField {
        visible: sheet.step === MyAccountDesk.Password
        width: parent.width
        label: qsTr("Again")
        problem: again.text !== "" && again.text !== fresh.text ? qsTr("The two new passwords are not the same.") : ""
        UField {
            id: again
            objectName: "newPasswordAgain"
            width: parent.width
            echoMode: TextInput.Password
            wrong: text !== "" && text !== fresh.text
            Accessible.name: qsTr("New password again")
            onAccepted: sheet.submit()
        }
    }
    FormField {
        visible: sheet.step === MyAccountDesk.FactorKey
        width: parent.width
        label: qsTr("Key")
        Column {
            width: parent.width
            spacing: 4
            USelectable {
                objectName: "factorKey"
                width: parent.width
                text: sheet.desk.key
                font.family: Theme.mono
                Accessible.name: qsTr("Key")
            }
            Row {
                spacing: 4
                UButton {
                    objectName: "copyKey"
                    kind: "quiet"
                    text: qsTr("Copy key")
                    onClicked: sheet.desk.copyKey()
                }
                UButton {
                    objectName: "copyLink"
                    kind: "quiet"
                    text: qsTr("Copy link")
                    onClicked: sheet.desk.copyLink()
                }
                UInfo {
                    about: qsTr("the link")
                    words: qsTr("It starts with otpauth:// and has the same key in it. Paste it into a password manager that makes codes, in place of typing the key. Keep it as secret as the key.")
                }
            }
        }
    }
    FormField {
        visible: sheet.asksPassword
        width: parent.width
        label: qsTr("Password")
        info: sheet.step === MyAccountDesk.Factor ? qsTr("With a second factor you sign in with your password and a code of six digits. An authenticator app on your phone, or your password manager, makes a new code every 30 seconds. Whoever steals only the password can't sign in.") : ""
        article: "second-factor"
        UField {
            id: password
            objectName: "myPassword"
            width: parent.width
            echoMode: TextInput.Password
            Accessible.name: qsTr("Password")
            onAccepted: {
                if (sheet.step === MyAccountDesk.TurnOff) {
                    digits.forceActiveFocus(Qt.TabFocusReason);
                } else {
                    sheet.submit();
                }
            }
        }
    }
    FormField {
        visible: sheet.asksCode
        width: parent.width
        label: qsTr("Code")
        hint: sheet.step === MyAccountDesk.TurnOff ? qsTr("From your app, or a recovery code") : ""
        UField {
            id: digits
            objectName: "myCode"
            width: parent.width
            Accessible.name: qsTr("Code")
            onAccepted: sheet.submit()
        }
    }
    USelectable {
        objectName: "recoveryCodes"
        visible: sheet.codes
        width: parent.width
        text: sheet.desk.codes
        font.family: Theme.mono
        Accessible.name: qsTr("Recovery codes")
    }
    UButton {
        id: copy
        objectName: "copyCodes"
        visible: sheet.codes
        kind: "quiet"
        text: qsTr("Copy codes")
        onClicked: sheet.desk.copyCodes()
    }
    UCheck {
        objectName: "keptCodes"
        visible: sheet.codes
        width: parent.width
        text: qsTr("I have kept these codes somewhere safe")
        on: sheet.desk.kept
        onClicked: sheet.desk.kept = !sheet.desk.kept
    }
    UText {
        objectName: "myProblem"
        width: parent.width
        visible: text !== ""
        text: sheet.desk.problem
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    Item {
        visible: sheet.bare
        width: parent.width
        height: Theme.control
        UText {
            visible: !sheet.facts && !sheet.ready
            width: parent.width - buttons.width - 12
            anchors.verticalCenter: parent.verticalCenter
            text: sheet.whyNot
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        Row {
            id: buttons
            anchors.right: parent.right
            spacing: 8
            UButton {
                objectName: "putAway"
                visible: !sheet.codes
                text: sheet.facts ? qsTr("Close") : qsTr("Not now")
                onClicked: sheet.close()
            }
            UButton {
                objectName: "goOn"
                visible: !sheet.facts
                kind: "main"
                text: sheet.desk.verb
                enabled: sheet.ready
                onClicked: sheet.submit()
            }
        }
    }
}
