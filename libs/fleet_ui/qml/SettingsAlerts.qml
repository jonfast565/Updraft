pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What the fleet server raises an alert for, and whom it tells. The password and the webhook's secret are only in their fields, until they
// are saved or this is left.
Column {
    id: page
    required property AlertsForm form
    readonly property string why: form.busy || form.ready ? form.whyNot(password.text, secret.text) : ""
    readonly property int narrow: 90
    topPadding: 10
    spacing: 8
    Connections {
        target: page.form
        function onWiped(): void {
            password.clear();
            secret.clear();
        }
    }
    component Entry: FormField {
        id: entry
        required property int slot
        property string sample
        property real room: parent?.width ?? 0
        width: room
        problem: page.form.problems[slot]
        UField {
            objectName: "alerts" + entry.slot
            width: entry.room
            text: page.form.texts[entry.slot]
            placeholderText: entry.sample
            wrong: entry.problem !== ""
            Accessible.name: entry.label
            onTextEdited: page.form.type(entry.slot, text)
        }
    }
    component Secret: FormField {
        id: hidden
        property alias text: secretField.text
        property bool there
        UField {
            id: secretField
            width: parent.width
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            placeholderText: hidden.there ? qsTr("Saved on the server") : ""
            Accessible.name: hidden.label
        }
        function clear(): void {
            secretField.clear();
        }
    }
    component Trial: Row {
        id: trial
        property string button
        property string named
        property string why
        signal asked
        spacing: 8
        UButton {
            objectName: trial.button
            text: qsTr("Send a test")
            Accessible.name: trial.named
            why: trial.why
            enabled: why === ""
            onClicked: trial.asked()
        }
        UText {
            visible: text !== ""
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            text: trial.why
            color: Theme.muted
            font.pixelSize: Theme.small
        }
    }
    component Line: Rectangle {
        width: page.width
        height: 1
        color: Theme.line
    }
    component Part: Column {
        x: Theme.pad
        width: Math.min(page.width - 2 * x, 560)
        spacing: 8
    }
    UText {
        objectName: "alertsWords"
        x: Theme.pad
        width: parent.width - 2 * x
        visible: text !== ""
        text: page.form.words
        color: Theme.muted
    }
    Part {
        visible: page.form.ready
        USwitch {
            objectName: "alertsContact"
            width: parent.width
            text: qsTr("Machines nobody hears from")
            info: qsTr("An alert is raised when a machine has sent no report for this long. Raise the time for laptops that are often off, or watch only machines with a tag, such as servers.") + (page.form.contactHint !== "" ? " " + page.form.contactHint : "")
            article: "alerts"
            checked: page.form.contact
            Keys.onReturnPressed: click()
            onToggled: page.form.contact = checked
        }
        Row {
            visible: page.form.contact
            spacing: 16
            Entry {
                slot: AlertsForm.ContactMinutes
                label: qsTr("After minutes")
                room: 120
            }
            Entry {
                slot: AlertsForm.ContactTag
                label: qsTr("Only with the tag")
                sample: qsTr("All machines")
                room: 220
            }
        }
    }
    Line {
        visible: page.form.ready
    }
    Part {
        visible: page.form.ready
        USwitch {
            objectName: "alertsHelp"
            width: parent.width
            text: qsTr("Requests for help")
            info: qsTr("An alert is raised when somebody at a machine asks for help in Updraft. It names the machine and the subject. What they wrote is only on the Overview here.")
            article: "alerts"
            checked: page.form.help
            Keys.onReturnPressed: click()
            onToggled: page.form.help = checked
        }
    }
    Line {
        visible: page.form.ready
    }
    Part {
        visible: page.form.ready
        USwitch {
            objectName: "alertsRights"
            width: parent.width
            text: qsTr("Administrators for a time")
            info: qsTr("Alerts are raised when somebody becomes administrator of a machine for a time, when the rights can't be taken back at the end, and when the machine has new administrators afterwards.")
            article: "alerts"
            checked: page.form.rights
            Keys.onReturnPressed: click()
            onToggled: page.form.rights = checked
        }
    }
    Line {
        visible: page.form.ready
    }
    Part {
        visible: page.form.ready
        USwitch {
            objectName: "alertsTrust"
            width: parent.width
            text: qsTr("Trust and certificates")
            info: qsTr("The trust file says who may approve. An alert is raised when a machine refuses the newest one, or still has the old one after a day. A key you revoked still counts on such a machine. Also three weeks before the fleet server's own certificate ends: after that it approves nothing, and old systems stop talking to it.")
            article: "alerts"
            checked: page.form.trust
            Keys.onReturnPressed: click()
            onToggled: page.form.trust = checked
        }
    }
    Line {
        visible: page.form.ready
    }
    Part {
        visible: page.form.ready
        Row {
            spacing: 4
            UText {
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Rules that fail")
                font.weight: Font.Medium
            }
            UInfo {
                about: qsTr("rules")
                article: "alerts"
                words: qsTr("An alert is raised for each machine that fails a rule you tick here. They come from the Compliance page. For a disk that fills up, for example, add the rule disk.free >= 10 GB there first. A machine that doesn't report what the rule checks raises nothing. An exception for a machine ends its alert.")
            }
        }
        UText {
            objectName: "alertsNoRules"
            visible: page.form.rules.count === 0
            width: parent.width
            text: qsTr("There are no compliance rules yet.")
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        Repeater {
            model: page.form.rules
            Item {
                id: rule
                required property string key
                required property string text
                required property bool on
                required property string minutes
                required property string problem
                width: parent?.width ?? 0
                height: Math.max(tick.height, after.visible ? after.height : 0)
                UCheck {
                    id: tick
                    objectName: "alertsRule-" + rule.key
                    width: parent.width - (after.visible ? after.width + 8 : 0)
                    text: rule.text
                    on: rule.on
                    onClicked: page.form.tick(rule.key)
                }
                Column {
                    id: after
                    visible: rule.on
                    anchors.right: parent.right
                    width: 190
                    Row {
                        spacing: 6
                        UText {
                            height: Theme.control
                            verticalAlignment: Text.AlignVCenter
                            text: qsTr("after")
                            color: Theme.muted
                        }
                        UField {
                            objectName: "alertsAfter-" + rule.key
                            width: page.narrow
                            text: rule.minutes
                            wrong: rule.problem !== ""
                            Accessible.name: qsTr("Minutes that “%1” has to fail").arg(rule.text)
                            onTextEdited: page.form.setRuleMinutes(rule.key, text)
                        }
                        UText {
                            height: Theme.control
                            verticalAlignment: Text.AlignVCenter
                            text: qsTr("minutes")
                            color: Theme.muted
                        }
                    }
                    UText {
                        visible: text !== ""
                        width: parent.width
                        text: rule.problem
                        color: Theme.tones[5]
                        font.pixelSize: Theme.small
                    }
                }
            }
        }
    }
    Line {
        visible: page.form.ready
    }
    Part {
        visible: page.form.ready
        USwitch {
            objectName: "alertsMail"
            width: parent.width
            text: qsTr("Tell by mail")
            info: qsTr("The server sends a mail when an alert is raised and when it is over, through the mail server you give here. A mail has the names of the machines in it, so choose who gets it.")
            article: "alerts"
            checked: page.form.mail
            Keys.onReturnPressed: click()
            onToggled: page.form.mail = checked
        }
        ToneNote {
            objectName: "alertsMailTrouble"
            width: parent.width
            text: page.form.mailTrouble === "" ? "" : qsTr("Not sent: %1").arg(page.form.mailTrouble)
            tone: 5
        }
        Column {
            visible: page.form.mail
            width: parent.width
            spacing: 8
            Entry {
                slot: AlertsForm.MailTo
                label: qsTr("To")
                sample: "ann@example.com, bo@example.com"
            }
            Entry {
                slot: AlertsForm.MailFrom
                label: qsTr("From")
                sample: "updraft@example.com"
            }
            Row {
                width: parent.width
                spacing: 16
                Entry {
                    slot: AlertsForm.MailServer
                    label: qsTr("Mail server")
                    sample: "smtp.example.com"
                    room: Math.round((page.form.mail ? parent.width : 0) - page.narrow - 16)
                }
                Entry {
                    slot: AlertsForm.MailPort
                    label: qsTr("Port")
                    room: page.narrow
                }
            }
            FormField {
                width: parent.width
                label: qsTr("Encryption")
                problem: page.form.problems[AlertsForm.MailSecurity]
                USelect {
                    objectName: "alertsSecurity"
                    width: parent.width
                    model: page.form.securities
                    currentIndex: page.form.security
                    Accessible.name: qsTr("Encryption")
                    onActivated: index => page.form.security = index
                }
            }
            Entry {
                slot: AlertsForm.MailUser
                label: qsTr("User name")
                sample: qsTr("None")
            }
            Secret {
                id: password
                objectName: "alertsPassword"
                width: parent.width
                visible: page.form.texts[AlertsForm.MailUser] !== ""
                label: qsTr("Password")
                there: page.form.passwordSet
            }
            Trial {
                button: "alertsTestMail"
                named: qsTr("Send a test mail")
                why: page.form.ready ? page.form.whyNotTest(false, password.text, secret.text) : ""
                onAsked: page.form.test(false, password.text, secret.text)
            }
        }
    }
    Line {
        visible: page.form.ready
    }
    Part {
        visible: page.form.ready
        USwitch {
            objectName: "alertsWebhook"
            width: parent.width
            text: qsTr("Tell a webhook")
            checked: page.form.webhook
            Keys.onReturnPressed: click()
            onToggled: page.form.webhook = checked
        }
        ToneNote {
            objectName: "alertsWebhookTrouble"
            width: parent.width
            text: page.form.webhookTrouble === "" ? "" : qsTr("Not sent: %1").arg(page.form.webhookTrouble)
            tone: 5
        }
        Column {
            visible: page.form.webhook
            width: parent.width
            spacing: 8
            Entry {
                slot: AlertsForm.WebhookUrl
                label: qsTr("Address")
                sample: "hooks.example.com/updraft"
            }
            Secret {
                id: secret
                objectName: "alertsSecret"
                width: parent.width
                label: qsTr("Secret it checks the signature with")
                hint: qsTr("At least 16 characters")
                there: page.form.secretSet
            }
            Trial {
                button: "alertsTestWebhook"
                named: qsTr("Send a test to the webhook")
                why: page.form.ready ? page.form.whyNotTest(true, password.text, secret.text) : ""
                onAsked: page.form.test(true, password.text, secret.text)
            }
        }
    }
    Line {
        visible: page.form.ready
    }
    Part {
        visible: page.form.ready
        USwitch {
            objectName: "alertsQuiet"
            width: parent.width
            text: qsTr("Quiet times")
            hint: checked ? qsTr("By the server's clock: %1 now").arg(page.form.clock) : ""
            info: qsTr("Alerts go on, but nobody is told about them in these hours. What happened meanwhile comes as one message when they end.")
            article: "alerts"
            checked: page.form.quiet
            Keys.onReturnPressed: click()
            onToggled: page.form.quiet = checked
        }
        Row {
            visible: page.form.quiet
            spacing: 16
            Entry {
                slot: AlertsForm.QuietFrom
                label: qsTr("From")
                room: page.narrow
            }
            Entry {
                slot: AlertsForm.QuietTo
                label: qsTr("To")
                room: page.narrow
            }
        }
    }
    Line {
        visible: page.form.ready
    }
    Part {
        visible: page.form.ready
        Row {
            spacing: 8
            UButton {
                objectName: "alertsSave"
                kind: "main"
                text: qsTr("Save")
                enabled: page.why === ""
                why: page.why
                onClicked: page.form.save(password.text, secret.text)
            }
            UButton {
                objectName: "alertsUndo"
                visible: page.form.edited
                kind: "quiet"
                text: qsTr("Undo")
                Accessible.name: qsTr("Undo what was changed here")
                onClicked: page.form.undo()
            }
            UText {
                visible: page.form.edited && page.why === ""
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Not saved yet")
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
        UText {
            objectName: "alertsWhy"
            width: parent.width
            visible: text !== ""
            text: page.why
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        ToneNote {
            objectName: "alertsSaid"
            width: parent.width
            text: page.form.said
            tone: page.form.saidTone
        }
    }
}
