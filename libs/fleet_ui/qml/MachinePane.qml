pragma ComponentBehavior: Bound
import QtQuick
import QtQml.Models
import QtQuick.Templates as T
import Updraft.Style

// The machine that is chosen; or, with several, how many and what can be done with all of them.
Item {
    id: pane
    required property MachinesDesk desk
    readonly property MachineDetail one: desk.detail
    readonly property bool single: desk.chosen === 1
    signal menuAsked(Item from, real x, real y)
    signal pastScriptsAsked
    signal settingsAsked
    Column {
        id: head
        x: Theme.pad
        y: 10
        width: parent.width - 2 * x
        spacing: 6
        Item {
            width: parent.width
            height: called.height
            UText {
                id: called
                objectName: "machineName"
                width: parent.width - 30
                text: pane.desk.chosenText + (pane.single ? "" : qsTr(" chosen"))
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            UIconButton {
                objectName: "closeDetail"
                anchors {
                    right: parent.right
                    rightMargin: -8
                    verticalCenter: parent.verticalCenter
                }
                text: qsTr("Close")
                glyph: UIcon.Cancel
                onClicked: pane.desk.list.clear()
            }
        }
        Flow {
            width: parent.width
            spacing: 8
            visible: pane.single
            UBadge {
                objectName: "machineStatus"
                text: pane.one.status
                tone: pane.one.statusTone
            }
            UText {
                visible: text !== ""
                height: 18
                verticalAlignment: Text.AlignVCenter
                text: pane.one.lastSeen
                font.pixelSize: Theme.small
                color: Theme.muted
                HoverHandler {
                    id: overSeen
                }
                UTip {
                    text: pane.one.seenAt
                    shown: overSeen.hovered && text !== ""
                }
            }
            UText {
                visible: text !== ""
                height: 18
                verticalAlignment: Text.AlignVCenter
                text: pane.one.about
                font.pixelSize: Theme.small
                color: Theme.muted
            }
        }
        Flow {
            width: parent.width
            spacing: 12
            visible: !pane.single
            Repeater {
                model: pane.desk.chosenBy
                UBadge {
                    required property var modelData
                    text: qsTr("%1 %2").arg(modelData.machines).arg(modelData.status)
                    tone: modelData.tone
                }
            }
        }
        Flow {
            id: buttons
            readonly property string why: pane.desk.whyNot
            readonly property string whyOne: pane.single ? why : qsTr("For one machine at a time.")
            width: parent.width
            spacing: 4
            UButton {
                objectName: "send"
                kind: "main"
                text: qsTr("Send…")
                enabled: buttons.why === ""
                why: buttons.why
                onClicked: pane.desk.send()
            }
            Tool {
                objectName: "terminal"
                glyph: UIcon.Terminal
                tip: qsTr("Terminal…")
                why: pane.desk.whyNotTerminal
                onClicked: pane.desk.terminal()
            }
            Tool {
                objectName: "desktop"
                glyph: UIcon.Screen
                tip: qsTr("Desktop…")
                why: pane.desk.whyNotDesktop
                onClicked: pane.desk.desktop()
            }
            Tool {
                objectName: "manage"
                glyph: UIcon.Activity
                tip: qsTr("Services and logs…")
                why: pane.desk.whyNotManage
                onClicked: pane.desk.manage()
            }
            Tool {
                objectName: "files"
                glyph: UIcon.Folder
                tip: qsTr("Files…")
                why: pane.desk.whyNotFiles
                onClicked: pane.desk.files()
            }
            Tool {
                objectName: "runScript"
                glyph: UIcon.Script
                tip: qsTr("Run script…")
                why: buttons.why
                onClicked: pane.desk.runScript()
            }
            Tool {
                objectName: "pastScripts"
                glyph: UIcon.Clock
                tip: qsTr("Past scripts")
                why: pane.single ? "" : buttons.whyOne
                onClicked: pane.pastScriptsAsked()
            }
            Tool {
                id: results
                objectName: "results"
                glyph: UIcon.Details
                tip: qsTr("Results")
                menu: true
                onClicked: past.popup(results, 0, results.height + 2)
            }
            Tool {
                objectName: "wake"
                glyph: UIcon.Power
                tip: pane.desk.wakeText
                why: buttons.why !== "" ? buttons.why : pane.desk.asleep > 0 ? "" : qsTr("Online already.")
                onClicked: pane.desk.wake()
            }
            Tool {
                objectName: "tags"
                glyph: UIcon.Tag
                tip: pane.single ? qsTr("Tags and note…") : qsTr("Tags…")
                why: buttons.why
                onClicked: pane.desk.editAbout()
            }
            Tool {
                objectName: "machineSettings"
                glyph: UIcon.Settings
                tip: qsTr("Settings")
                why: pane.single ? "" : buttons.whyOne
                onClicked: pane.settingsAsked()
            }
            Tool {
                objectName: "forget"
                glyph: UIcon.Trash
                tip: qsTr("Forget…")
                why: pane.desk.whyNotForget
                onClicked: pane.desk.askToForget()
            }
            Tool {
                id: more
                objectName: "more"
                glyph: UIcon.More
                tip: qsTr("More actions")
                onClicked: pane.menuAsked(more, 0, more.height + 2)
            }
        }
        StaleNote {
            visible: pane.single && text !== ""
            what: pane.desk.chosenText
            text: pane.one.stale
            onAgain: pane.one.ask()
        }
        UText {
            objectName: "whyNot"
            width: parent.width
            visible: text !== ""
            text: pane.desk.whyNot
            font.pixelSize: Theme.small
            color: Theme.muted
        }
    }
    component Tool: UButton {
        enabled: why === ""
    }
    UMenu {
        id: past
        property var all: []
        onAboutToShow: all = pane.desk.results()
        UMenuItem {
            text: qsTr("None yet")
            enabled: false
            visible: past.all.length === 0
            height: visible ? implicitHeight : 0
        }
        Instantiator {
            model: past.all
            delegate: UMenuItem {
                required property var modelData
                text: modelData.text
                onTriggered: pane.desk.showResults(modelData.command)
            }
            onObjectAdded: (at, item) => past.insertItem(at + 1, item as UMenuItem)
            onObjectRemoved: (at, item) => past.removeItem(item as UMenuItem)
        }
    }
    Rectangle {
        anchors {
            top: head.bottom
            topMargin: 9
        }
        visible: !pane.single
        width: parent.width
        height: 1
        color: Theme.line
    }
    UChoice {
        id: tabs
        objectName: "tabs"
        visible: pane.single
        anchors {
            top: head.bottom
            topMargin: 6
        }
        x: Theme.pad - 8
        width: parent.width - x
        name: qsTr("About this machine")
        readonly property var shown: [MachineDetail.Summary, MachineDetail.Software, MachineDetail.Compliance, ...(pane.one.accounts.told ? [MachineDetail.Accounts] : []), MachineDetail.History, MachineDetail.Transfers, ...(pane.one.vms.total > 0 ? [MachineDetail.Vms] : [])]
        options: shown.map(tab => [qsTr("Summary"), qsTr("Software"), pane.one.failing > 0 ? qsTr("Compliance (%1)").arg(pane.one.failing) : qsTr("Compliance"), qsTr("Accounts"), qsTr("History"), qsTr("Virtual machines"), qsTr("Transfers")][tab])
        current: shown.indexOf(pane.one.tab)
        onPicked: at => pane.one.tab = shown[at]
    }
    Flickable {
        id: page
        visible: pane.single && pane.one.tab !== MachineDetail.Transfers
        anchors {
            left: parent.left
            right: parent.right
            top: tabs.bottom
            bottom: parent.bottom
        }
        clip: true
        contentHeight: part.implicitHeight + 12
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Loader {
            id: part
            width: page.width
            sourceComponent: [summary, software, compliance, people, history, virtuals, null][pane.one.tab]
            onSourceComponentChanged: page.contentY = 0
        }
    }
    TransfersPane {
        visible: pane.single && pane.one.tab === MachineDetail.Transfers
        anchors {
            left: parent.left
            right: parent.right
            top: tabs.bottom
            bottom: parent.bottom
        }
        desk: pane.one.transfers
        title: ""
    }
    Component {
        id: summary
        MachineSummary {
            one: pane.one
        }
    }
    Component {
        id: software
        MachineSoftware {
            one: pane.one
        }
    }
    Component {
        id: compliance
        MachineCompliance {
            one: pane.one
        }
    }
    Component {
        id: people
        MachineAccountsView {
            accounts: pane.one.accounts
            why: pane.desk.whyNotAccounts
        }
    }
    Component {
        id: history
        MachineChanges {
            one: pane.one
        }
    }
    Component {
        id: virtuals
        MachineVmsView {
            vms: pane.one.vms
            why: pane.desk.whyNotVms
        }
    }
}
