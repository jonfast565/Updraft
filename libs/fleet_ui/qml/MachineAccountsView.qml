pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Core

// The local accounts of the machine. The buttons are about the one that is chosen.
Column {
    id: view
    required property MachineAccounts accounts
    required property string why       // the role does not allow it
    GroupHeading {
        text: qsTr("Local accounts")
    }
    UText {
        objectName: "accountsNote"
        visible: text !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        bottomPadding: 4
        text: view.accounts.note
        color: Theme.muted
    }
    Repeater {
        model: view.accounts.rows
        UListRow {
            required property string name
            required property bool ticked
            required line
            required end
            required tone
            objectName: "account-" + key
            width: view.width
            focusPolicy: Qt.TabFocus
            text: name
            selected: ticked
            ring: visualFocus
            onClicked: view.accounts.choose(key)
            Keys.onReturnPressed: view.accounts.choose(key)
        }
    }
    Flow {
        visible: view.accounts.rows.count > 0
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 8
        spacing: 6
        Repeater {
            model: view.accounts.acts
            UButton {
                required property var modelData
                objectName: "accountAct-" + modelData.op
                text: modelData.text
                enabled: modelData.on && view.why === ""
                why: view.why !== "" ? view.why : modelData.why
                onClicked: view.accounts.act(modelData.op)
            }
        }
    }
    USheet {
        id: sheet
        objectName: "letSheet"
        title: view.accounts.letTitle
        words: qsTr("They then do it in Updraft on that computer, each time with a reason, and you see it here. You approve this next.")
        verb: qsTr("Let them…")
        stays: true
        ready: view.accounts.most.problem === ""
        why: view.accounts.most.problem
        onSubmitted: {
            sheet.close();
            view.accounts.let();
        }
        Connections {
            target: view.accounts
            function onLetAsked(): void {
                sheet.open();
            }
        }
        HowLongField {
            width: parent.width
            label: qsTr("At most, each time")
            time: view.accounts.most
        }
    }
}
