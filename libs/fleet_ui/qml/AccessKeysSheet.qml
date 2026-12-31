pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// A new access key for an AI client or another program, and the key as it is shown once.
USheet {
    id: sheet
    required property AccessKeysDesk desk
    readonly property int step: desk.step
    readonly property bool making: step === AccessKeysDesk.New
    readonly property bool made: step === AccessKeysDesk.Made
    readonly property string whyNot: making ? desk.whyNotCreate(password.text) : made && !desk.kept ? qsTr("Keep the key first.") : ""
    objectName: "accessKeysSheet"
    title: made ? qsTr("Your access key") : qsTr("New access key")
    words: made ? qsTr("It is shown only now. Whoever has it can do what you ticked, in your name.") : ""
    width: Math.min(560, (T.Overlay.overlay?.width ?? 600) - 40)
    stays: true
    bare: made
    verb: qsTr("Make key")
    ready: whyNot === ""
    why: whyNot
    closePolicy: made || desk.busy ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape
    function begin(): void {
        if (visible) {
            (made ? copy : named).forceActiveFocus(Qt.TabFocusReason);
        }
    }
    onSubmitted: desk.create(password.text)
    onClosed: {
        password.text = "";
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
            password.text = "";
            Qt.callLater(sheet.begin);
        }
    }
    FormField {
        visible: sheet.making
        width: parent.width
        label: qsTr("Name")
        problem: sheet.desk.nameProblem
        hint: qsTr("Where it is used, such as: Claude on my laptop")
        UField {
            id: named
            objectName: "keyName"
            width: parent.width
            text: sheet.desk.name
            wrong: sheet.desk.nameProblem !== ""
            Accessible.name: qsTr("Name")
            onTextEdited: sheet.desk.name = text
            onAccepted: password.forceActiveFocus(Qt.TabFocusReason)
        }
    }
    FormField {
        visible: sheet.making
        width: parent.width
        label: qsTr("Works for")
        USelect {
            objectName: "keyPeriod"
            width: Math.min(200, parent.width)
            model: sheet.desk.periods
            currentIndex: sheet.desk.period
            Accessible.name: qsTr("Works for")
            onActivated: index => sheet.desk.period = index
        }
    }
    Column {
        visible: sheet.making
        x: -2
        width: parent.width
        Repeater {
            model: sheet.desk.scopes
            UCheck {
                required text
                required hint
                required property string key
                required property bool ticked
                required property string whyNot
                objectName: "scope-" + key
                width: parent.width
                on: ticked
                enabled: whyNot === "" && key !== "read"
                onClicked: sheet.desk.toggle(key)
            }
        }
    }
    FormField {
        visible: sheet.making
        width: parent.width
        label: qsTr("Your password")
        UField {
            id: password
            objectName: "keyPassword"
            width: parent.width
            echoMode: TextInput.Password
            Accessible.name: qsTr("Your password")
            onAccepted: {
                if (sheet.ready) {
                    sheet.submitted();
                }
            }
        }
    }
    UText {
        objectName: "keyRefused"
        visible: sheet.making && text !== ""
        width: parent.width
        text: sheet.desk.refused
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }

    FormField {
        visible: sheet.made
        width: parent.width
        label: qsTr("Key")
        USelectable {
            objectName: "keySecret"
            width: parent.width
            text: sheet.desk.secret
            font.family: Theme.mono
            Accessible.name: qsTr("Key")
        }
    }
    FormField {
        visible: sheet.made
        width: parent.width
        label: qsTr("Address")
        USelectable {
            objectName: "keyAddress"
            width: parent.width
            text: sheet.desk.address
            font.family: Theme.mono
            Accessible.name: qsTr("Address")
        }
    }
    Row {
        visible: sheet.made
        spacing: 4
        UButton {
            id: copy
            objectName: "copyAccessKey"
            text: qsTr("Copy key")
            onClicked: sheet.desk.copyKey()
        }
        UButton {
            objectName: "copyCommand"
            text: qsTr("Copy command for Claude Code")
            onClicked: sheet.desk.copyCommand()
        }
    }
    UCheck {
        objectName: "keptKey"
        visible: sheet.made
        width: parent.width
        text: qsTr("I have kept the key somewhere safe")
        on: sheet.desk.kept
        onClicked: sheet.desk.kept = !sheet.desk.kept
    }

    Item {
        visible: sheet.bare
        width: parent.width
        height: Theme.control
        UText {
            objectName: "whyNotKey"
            visible: text !== ""
            anchors {
                left: parent.left
                right: leave.left
                rightMargin: 10
                verticalCenter: parent.verticalCenter
            }
            text: sheet.whyNot
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        UButton {
            id: leave
            objectName: "leaveKeys"
            anchors.right: parent.right
            text: qsTr("Done")
            kind: "main"
            enabled: sheet.ready
            why: sheet.whyNot
            onClicked: sheet.desk.back()
        }
    }
}
