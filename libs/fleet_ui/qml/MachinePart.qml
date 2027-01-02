pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One machine's share of the page that is shown: the same whether one machine is chosen or many.
Loader {
    id: part
    required property MachineDetail one
    required property int tab
    sourceComponent: [summary, software, compliance, people, history, virtuals, null][tab]
    Component {
        id: summary
        MachineSummary {
            one: part.one
        }
    }
    Component {
        id: software
        MachineSoftware {
            one: part.one
        }
    }
    Component {
        id: compliance
        MachineCompliance {
            one: part.one
        }
    }
    Component {
        id: people
        Column {
            MachineAccountsView {
                visible: part.one.accounts.told
                width: parent.width
                accounts: part.one.accounts
                why: part.one.whyNotAccounts
            }
            UText {
                visible: !part.one.accounts.told
                x: Theme.pad
                topPadding: 10
                text: part.one.known ? qsTr("Not reported.") : qsTr("Loading")
                color: Theme.muted
            }
        }
    }
    Component {
        id: history
        MachineChanges {
            one: part.one
        }
    }
    Component {
        id: virtuals
        Column {
            MachineVmsView {
                visible: part.one.vms.total > 0 || part.one.vms.offers.length > 0
                width: parent.width
                vms: part.one.vms
                why: part.one.whyNotVms
            }
            UText {
                visible: part.one.vms.total === 0 && part.one.vms.offers.length === 0
                x: Theme.pad
                topPadding: 10
                text: part.one.known ? qsTr("None.") : qsTr("Loading")
                color: Theme.muted
            }
        }
    }
}
