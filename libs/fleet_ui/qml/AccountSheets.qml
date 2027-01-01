pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// What the Accounts page asks: a new account, a password, or a company sign-in.
Item {
    id: all
    required property AccountsDesk desk
    readonly property AccountForm form: desk.form
    function link(): void {
        linking.open();
    }
    Connections {
        target: all.form
        function onAsked(): void {
            sheet.shown = false;
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    Connections {
        target: all.desk
        function onEmptied(): void {
            for (const open of [sheet, linking]) {
                open.close();
            }
        }
    }
    USheet {
        id: sheet
        property bool shown: false
        objectName: "accountSheet"
        title: all.form.title
        words: all.form.words
        verb: all.form.verb
        ready: all.form.whyNot === ""
        why: all.form.whyNot
        stays: true
        bare: all.form.made                              // no Cancel: the password would be gone
        closePolicy: all.form.made ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape
        first: all.form.fresh ? named : password
        onSubmitted: all.form.save()
        onClosed: all.form.close()
        FormField {
            visible: all.form.fresh && !all.form.made
            width: parent.width
            label: qsTr("User name")
            problem: all.form.userProblem
            UField {
                id: named
                objectName: "newUser"
                width: parent.width
                text: all.form.user
                wrong: all.form.userProblem !== ""
                Accessible.name: qsTr("User name")
                onTextEdited: all.form.user = text
                onAccepted: all.form.save()
            }
        }
        FormField {
            visible: all.form.fresh && !all.form.made
            width: parent.width
            label: qsTr("Display name")
            problem: all.form.nameProblem
            UField {
                objectName: "newDisplayName"
                width: parent.width
                text: all.form.name
                wrong: all.form.nameProblem !== ""
                Accessible.name: qsTr("Display name")
                onTextEdited: all.form.name = text
                onAccepted: all.form.save()
            }
        }
        FormField {
            visible: all.form.fresh && !all.form.made
            width: parent.width
            label: qsTr("Role")
            USelect {
                objectName: "newRole"
                width: parent.width
                model: all.form.roles
                currentIndex: all.form.role
                Accessible.name: qsTr("Role")
                onActivated: index => all.form.role = index
            }
        }
        FormField {
            width: parent.width
            label: all.form.made ? "" : qsTr("First password")
            info: qsTr("For the first sign-in only: the person has to choose their own then. Hand it over in person, not by mail.")
            problem: all.form.passwordProblem
            hint: all.form.made ? "" : qsTr("At least 12 characters")
            Column {
                width: parent.width
                spacing: 6
                UField {
                    id: password
                    objectName: "firstPassword"
                    width: parent.width
                    text: all.form.password
                    readOnly: all.form.made
                    echoMode: sheet.shown ? TextInput.Normal : TextInput.Password
                    font.family: Theme.mono
                    wrong: all.form.passwordProblem !== ""
                    Accessible.name: qsTr("First password")
                    onTextEdited: all.form.password = text
                    onAccepted: all.form.save()
                }
                Row {
                    spacing: 4
                    UButton {
                        objectName: "revealPassword"
                        kind: "quiet"
                        text: sheet.shown ? qsTr("Hide") : qsTr("Show")
                        Accessible.name: sheet.shown ? qsTr("Hide the password") : qsTr("Show the password")
                        onClicked: sheet.shown = !sheet.shown
                    }
                    UButton {
                        objectName: "copyPassword"
                        kind: "quiet"
                        text: qsTr("Copy")
                        Accessible.name: qsTr("Copy the password")
                        enabled: all.form.password !== ""
                        onClicked: all.form.copy()
                    }
                    UButton {
                        objectName: "makePassword"
                        visible: !all.form.made
                        kind: "quiet"
                        text: qsTr("Make another")
                        Accessible.name: qsTr("Make another password")
                        onClicked: all.form.make()
                    }
                }
            }
        }
        UText {
            objectName: "accountRefused"
            width: parent.width
            visible: text !== ""
            text: all.form.refused
            color: Theme.tones[5]
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        UButton {
            objectName: "handedOver"
            visible: all.form.made
            anchors.right: parent.right
            kind: "main"
            text: qsTr("Done")
            onClicked: all.form.save()
        }
    }
    USheet {
        id: linking
        objectName: "linkSheet"
        title: qsTr("Link company sign-in")
        words: qsTr("Which company sign-in is %1? It opens this account from now on, and its own is disabled.").arg(all.desk.name)
        verb: qsTr("Link")
        ready: which.currentIndex >= 0
        why: qsTr("Choose one.")
        first: which
        onAboutToShow: which.currentIndex = -1
        onAccepted: all.desk.link(which.currentIndex)
        USelect {
            id: which
            objectName: "companyAccount"
            width: parent.width
            model: all.desk.companies
            Accessible.name: qsTr("Company sign-in")
        }
    }
}
