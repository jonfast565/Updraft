pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Signing in: name and password, then a code if the account wants one; or the company's sign-in.
USheet {
    id: sheet
    required property SignInModel model
    signal newFleetAsked
    signal serversAsked
    readonly property bool form: model.step === SignInModel.Form
    readonly property bool code: model.step === SignInModel.Code
    objectName: "signIn"
    title: code ? qsTr("Enter your code") : form ? qsTr("Sign in") : qsTr("Go on in your browser")
    words: form ? model.reason : code ? qsTr("From your authenticator app, or a recovery code.") : qsTr("This window goes on by itself once you have signed in there.")
    verb: model.busy ? qsTr("Checking") : form ? qsTr("Sign in") : code ? qsTr("Continue") : ""
    ready: !model.busy && server.text.trim() !== "" && (form ? user.text.trim() !== "" && password.text !== "" : !code || digits.text.trim() !== "")
    stays: true
    busy: model.busy || Activity.on
    backs: !form
    first: server.text === "" ? server : user.text === "" ? user : password
    function submit(): void {
        if (!ready) {
            return;
        }
        if (form) {
            model.withPassword(server.text, user.text, password.text);
        } else if (code) {
            model.withCode(digits.text);
        }
    }
    function wipe(): void {
        password.text = "";
        digits.text = "";
    }
    onAboutToShow: {
        wipe();
        server.text = model.server;
        user.text = model.user;
        if (model.server !== "") {
            model.lookAt(model.server);
        }
    }
    onSubmitted: submit()
    onBack: model.back()
    onClosed: {
        wipe();
        model.close();
    }
    Connections {
        target: sheet.model
        function onWanted(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
        function onServerChanged(): void {
            server.text = sheet.model.server;
        }
        function onStepChanged(): void {
            (sheet.code ? digits : password).forceActiveFocus(Qt.TabFocusReason);
        }
    }

    FormField {
        width: parent.width
        visible: sheet.form && !sheet.model.here
        label: qsTr("Server")
        Item {
            width: parent.width
            height: server.height
            UField {
                id: server
                objectName: "server"
                width: parent.width - known.width - 4
                placeholderText: "fleet.example.com"
                Accessible.name: qsTr("Server")
                onEditingFinished: {
                    if (text.trim() !== "") {
                        sheet.model.lookAt(text);
                    }
                }
                onAccepted: sheet.submit()
            }
            UIconButton {
                id: known
                objectName: "known"
                anchors.right: parent.right
                text: qsTr("Fleet servers…")
                glyph: UIcon.Details
                enabled: !sheet.model.busy
                onClicked: {
                    sheet.close();
                    sheet.serversAsked();
                }
            }
        }
    }
    UButton {
        objectName: "company"
        visible: sheet.form && sheet.model.company !== ""
        width: parent.width
        kind: sheet.model.companyOnly ? "main" : "plain"
        text: qsTr("Sign in with %1").arg(sheet.model.company)
        enabled: !sheet.model.busy
        onClicked: sheet.model.withCompany(server.text)
    }
    UText {
        visible: sheet.form && sheet.model.companyOnly
        width: parent.width
        text: qsTr("A password is only for local admins.")
        color: Theme.muted
    }
    FormField {
        width: parent.width
        visible: sheet.form
        label: qsTr("User")
        UField {
            id: user
            objectName: "user"
            width: parent.width
            Accessible.name: qsTr("User")
            onAccepted: sheet.submit()
        }
    }
    FormField {
        width: parent.width
        visible: sheet.form
        label: qsTr("Password")
        hint: sheet.model.forgets ? qsTr("This computer has no keyring, so you sign in each time.") : ""
        UField {
            id: password
            objectName: "password"
            width: parent.width
            echoMode: TextInput.Password
            Accessible.name: qsTr("Password")
            onAccepted: sheet.submit()
        }
    }
    FormField {
        width: parent.width
        visible: sheet.code
        label: qsTr("Code")
        UField {
            id: digits
            objectName: "code"
            width: parent.width
            Accessible.name: qsTr("Code")
            onAccepted: sheet.submit()
        }
    }
    UButton {
        objectName: "another"
        visible: sheet.form && sheet.model.here
        x: -7
        kind: "quiet"
        text: qsTr("Use another server")
        enabled: !sheet.model.busy
        onClicked: {
            sheet.model.useAnother();
            server.forceActiveFocus(Qt.TabFocusReason);
            server.selectAll();
        }
    }
    UButton {
        objectName: "newFleet"
        visible: sheet.form && !sheet.model.hereRuns
        x: -7
        kind: "quiet"
        text: qsTr("No fleet yet? Set one up…")
        enabled: !sheet.model.busy
        onClicked: {
            sheet.close();
            sheet.newFleetAsked();
        }
    }
    UText {
        objectName: "signInProblem"
        width: parent.width
        visible: text !== ""
        text: sheet.model.problem
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
