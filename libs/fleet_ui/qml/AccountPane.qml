pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// One account of the fleet server, or what the server asks of whoever signs in.
Item {
    id: pane
    required property AccountsDesk desk
    signal linkAsked
    Flickable {
        id: flick
        visible: pane.desk.state === AccountsDesk.Shown || pane.desk.state === AccountsDesk.NoMatch
        anchors.fill: parent
        contentHeight: (pane.desk.person ? one : rules).height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: one
            x: Theme.pad
            width: flick.width - 2 * x
            visible: pane.desk.person
            topPadding: 10
            spacing: 8
            Heading {
                objectName: "accountName"
                text: pane.desk.name
            }
            UBadge {
                objectName: "accountState"
                text: pane.desk.about
                tone: pane.desk.aboutTone
            }
            Facts {
                model: pane.desk.facts
            }
            FormField {
                width: parent.width
                label: qsTr("Role")
                USelect {
                    objectName: "accountRole"
                    width: Math.min(360, parent.width)
                    model: pane.desk.roles
                    currentIndex: pane.desk.role
                    Accessible.name: qsTr("Role")
                    onActivated: index => pane.desk.role = index
                }
            }
            UCheck {
                objectName: "accountDisabled"
                x: -2
                text: qsTr("Disabled")
                hint: qsTr("Nobody can sign in with it.")
                on: pane.desk.disabled
                onClicked: pane.desk.disabled = !pane.desk.disabled
            }
            Row {
                spacing: 8
                UButton {
                    objectName: "applyAccount"
                    kind: "main"
                    text: qsTr("Apply…")
                    Accessible.name: qsTr("Apply the changes to %1").arg(pane.desk.name)
                    enabled: why === ""
                    why: pane.desk.whyNotApply
                    onClicked: pane.desk.apply()
                }
                UButton {
                    objectName: "putBackAccount"
                    visible: pane.desk.whyNotApply === ""
                    kind: "quiet"
                    text: qsTr("Put back")
                    onClicked: pane.desk.putBack()
                }
                UText {
                    objectName: "whyNotApply"
                    visible: text !== ""
                    height: Theme.control
                    verticalAlignment: Text.AlignVCenter
                    text: pane.desk.whyNotApply
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
            }
            Item {
                width: 1
                height: 1
            }
            WhyRow {
                name: "resetPassword"
                width: parent.width
                text: qsTr("Reset password…")
                why: pane.desk.whyNotReset
                onClicked: pane.desk.resetPassword()
            }
            WhyRow {
                name: "resetFactor"
                width: parent.width
                text: qsTr("Reset second factor…")
                why: pane.desk.whyNotResetFactor
                onClicked: pane.desk.resetFactor()
            }
            WhyRow {
                name: "linkAccount"
                width: parent.width
                text: qsTr("Link company sign-in…")
                why: pane.desk.whyNotLink
                onClicked: pane.linkAsked()
            }
            Column {
                x: -Theme.pad
                width: flick.width
                GroupHeading {
                    text: qsTr("Sessions")
                }
                SessionRows {
                    objectName: "accountSessions"
                    width: parent.width
                    sessions: pane.desk.sessions
                }
            }
        }
        Column {
            id: rules
            x: Theme.pad
            width: flick.width - 2 * x
            visible: !pane.desk.person
            topPadding: 10
            spacing: 8
            Heading {
                text: qsTr("Signing in")
            }
            UText {
                objectName: "companyLine"
                width: parent.width
                text: pane.desk.company
                color: Theme.muted
            }
            Facts {
                model: pane.desk.companyFacts
            }
            ToneNote {
                objectName: "policyProblem"
                width: parent.width
                text: pane.desk.policyProblem
                tone: 5
            }
            UButton {
                objectName: "policyAgain"
                visible: pane.desk.policyProblem !== ""
                text: qsTr("Try again")
                onClicked: pane.desk.retry()
            }
            Column {
                x: -2
                width: parent.width
                Repeater {
                    model: pane.desk.policy
                    UCheck {
                        required text
                        required property string key
                        required property bool ticked
                        required property bool marked
                        required property string whyNot
                        objectName: "rule-" + key
                        width: parent.width
                        on: ticked
                        enabled: whyNot === ""
                        hint: whyNot !== "" ? whyNot : marked ? qsTr("Not applied yet") : ""
                        onClicked: pane.desk.togglePolicy(key)
                    }
                }
            }
            Row {
                visible: pane.desk.policy.count > 0
                spacing: 8
                UButton {
                    objectName: "applyPolicy"
                    kind: "main"
                    text: qsTr("Apply…")
                    Accessible.name: qsTr("Apply the rules for signing in")
                    enabled: why === ""
                    why: pane.desk.whyNotPolicy
                    onClicked: pane.desk.applyPolicy()
                }
                UButton {
                    objectName: "putBackPolicy"
                    visible: pane.desk.whyNotPolicy === ""
                    kind: "quiet"
                    text: qsTr("Put back")
                    onClicked: pane.desk.putBackPolicy()
                }
                UText {
                    visible: text !== ""
                    height: Theme.control
                    verticalAlignment: Text.AlignVCenter
                    text: pane.desk.whyNotPolicy
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
            }
        }
    }
    component Heading: UText {
        width: parent.width
        font.pixelSize: Theme.title
        font.weight: Font.Bold
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    component Facts: Column {
        id: facts
        property alias model: each.model
        x: -Theme.pad
        width: flick.width
        Rectangle {
            visible: each.count > 0
            width: parent.width
            height: 1
            color: Theme.line
        }
        Repeater {
            id: each
            UFact {
                required name
                required value
                objectName: "fact-" + name
            }
        }
    }
}
