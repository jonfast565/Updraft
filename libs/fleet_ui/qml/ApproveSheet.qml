import QtQuick
import Updraft.Packager
import Updraft.Style
import Updraft.Fleet.Sessions

// What is about to be approved, what is lost by it, and which key.
USheet {
    id: sheet
    required property ApproveDesk desk
    property bool here: true   // the window it is in is the one that is used
    objectName: "approveSheet"
    title: desk.title
    width: 480
    stays: true
    danger: desk.lossy
    verb: desk.verb
    ready: desk.whyNot === ""
    why: desk.whyNot
    first: desk.needReason ? reason : null
    onSubmitted: desk.approve()
    onClosed: desk.close()
    Connections {
        target: sheet.desk
        function onAsked(): void {
            if (sheet.here) {
                sheet.open();
            }
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    UText {
        objectName: "approveSummary"
        width: parent.width
        text: sheet.desk.summary
    }
    Item {
        visible: sheet.desk.warning !== ""
        width: parent.width
        height: told.height
        UIcon {
            width: 16
            height: 16
            y: 1
            name: UIcon.Alert
            color: Theme.tones[sheet.desk.lossy ? 5 : 4]
        }
        UText {
            id: told
            objectName: "approveWarning"
            x: 24
            width: parent.width - x
            text: sheet.desk.warning
        }
    }
    UCheck {
        objectName: "approveUnderstood"
        visible: sheet.desk.lossy
        width: parent.width
        text: qsTr("I understand that this cannot be undone")
        on: sheet.desk.understood
        onClicked: sheet.desk.understood = !sheet.desk.understood
    }
    FormField {
        visible: sheet.desk.needReason
        width: parent.width
        label: qsTr("Reason")
        hint: qsTr("Kept in the rollout's record.")
        UField {
            id: reason
            objectName: "approveReason"
            width: parent.width
            text: sheet.desk.reason
            Accessible.name: qsTr("Reason")
            onTextEdited: sheet.desk.reason = text
        }
    }
    UText {
        objectName: "byServer"
        visible: sheet.desk.byServer
        width: parent.width
        text: qsTr("The fleet server approves.")
        color: Theme.muted
    }
    UText {
        objectName: "withoutKey"
        visible: text !== ""
        width: parent.width
        text: sheet.desk.withoutKey
        color: Theme.muted
    }
    KeyEntry {
        wanted: !sheet.desk.byServer
        width: parent.width
        model: sheet.desk.key
    }
    UText {
        objectName: "approveProblem"
        width: parent.width
        visible: text !== ""
        text: sheet.desk.problem
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
