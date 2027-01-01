pragma ComponentBehavior: Bound
import QtQuick
import QtQml.Models
import QtQuick.Templates as T
import Updraft.Style

// The machines that are chosen, one or many: what can be done with them, and the same pages about them.
Item {
    id: pane
    required property MachinesDesk desk
    readonly property MachineDetails details: desk.details
    readonly property MachineDetail one: desk.detail
    readonly property bool moving: details.tab === MachineDetail.Transfers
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
        Item {
            width: parent.width
            height: presence.height
            visible: !pane.single
            Flow {
                id: presence
                width: parent.width - folding.width - 8
                spacing: 12
                Repeater {
                    model: pane.desk.chosenBy
                    UBadge {
                        required property var modelData
                        text: qsTr("%1 %2").arg(modelData.machines).arg(modelData.status)
                        tone: modelData.tone
                    }
                }
            }
            UButton {
                id: folding
                objectName: "foldAll"
                visible: !pane.moving
                anchors {
                    right: parent.right
                    rightMargin: -8
                    verticalCenter: parent.verticalCenter
                }
                height: 22
                kind: "quiet"
                text: pane.details.allClosed ? qsTr("Open all") : qsTr("Close all")
                onClicked: pane.details.toggleAll()
            }
        }
        Flow {
            id: buttons
            readonly property string why: pane.desk.whyNot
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
                tip: pane.single ? qsTr("Terminal…") : qsTr("Terminal on %1 machines…").arg(pane.desk.chosen)
                why: pane.desk.whyNotTerminal
                onClicked: pane.desk.terminal()
            }
            Tool {
                objectName: "desktop"
                glyph: UIcon.Screen
                tip: pane.single ? qsTr("Desktop…") : qsTr("Desktop on %1 machines…").arg(pane.desk.chosen)
                why: pane.desk.whyNotDesktop
                onClicked: pane.desk.desktop()
            }
            Tool {
                objectName: "manage"
                glyph: UIcon.Activity
                tip: pane.single ? qsTr("Services and logs…") : qsTr("Services and logs on %1 machines…").arg(pane.desk.chosen)
                why: pane.desk.whyNotManage
                onClicked: pane.desk.manage()
            }
            Tool {
                objectName: "files"
                glyph: UIcon.Folder
                tip: pane.single ? qsTr("Files…") : qsTr("Files on %1 machines…").arg(pane.desk.chosen)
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
    UChoice {
        id: tabs
        objectName: "tabs"
        part: "about"
        anchors {
            top: head.bottom
            topMargin: 6
        }
        x: Theme.pad - 8
        width: parent.width - x
        wraps: true
        name: pane.single ? qsTr("About this machine") : qsTr("About these machines")
        readonly property var shown: pane.details.tabs
        options: shown.map(tab => tab.text)
        current: shown.findIndex(tab => tab.tab === pane.details.tab)
        onPicked: at => pane.details.tab = shown[at].tab
    }
    Flickable {
        id: page
        visible: pane.single && !pane.moving
        anchors {
            left: parent.left
            right: parent.right
            top: tabs.bottom
            bottom: parent.bottom
        }
        clip: true
        contentHeight: shared.implicitHeight + 12
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        MachinePart {
            id: shared
            width: page.width
            one: pane.one
            tab: pane.details.tab
            onSourceComponentChanged: page.contentY = 0
        }
    }
    MachineRows {
        objectName: "machineRows"
        visible: !pane.single && !pane.moving
        anchors.fill: page
        details: pane.details
    }
    TransfersPane {
        visible: pane.moving
        anchors.fill: page
        desk: pane.details.transfers
        title: ""
    }
}
