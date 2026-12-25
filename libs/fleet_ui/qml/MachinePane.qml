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
    Column {
        id: head
        x: Theme.pad
        y: 9
        width: parent.width - 2 * x
        spacing: 6
        Item {
            width: parent.width
            height: called.height
            UText { id: called; objectName: "machineName"; width: parent.width - 30; text: pane.desk.chosenText + (pane.single ? "" : qsTr(" chosen")); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
            UIconButton { objectName: "closeDetail"; anchors { right: parent.right; rightMargin: -8; verticalCenter: parent.verticalCenter } text: qsTr("Close"); glyph: UIcon.Cancel; onClicked: pane.desk.list.clear() }
        }
        Flow {
            width: parent.width
            spacing: 8
            visible: pane.single
            UBadge { objectName: "machineStatus"; text: pane.one.status; tone: pane.one.statusTone }
            UText { visible: text !== ""; height: 18; verticalAlignment: Text.AlignVCenter; text: pane.one.lastSeen; font.pixelSize: Theme.small; color: Theme.muted; HoverHandler { id: overSeen } UTip { text: pane.one.seenAt; shown: overSeen.hovered && text !== "" } }
            UText { visible: text !== ""; height: 18; verticalAlignment: Text.AlignVCenter; text: pane.one.about; font.pixelSize: Theme.small; color: Theme.muted }
        }
        Flow {
            width: parent.width
            spacing: 12
            visible: !pane.single
            Repeater { model: pane.desk.chosenBy; UBadge { required property var modelData; text: qsTr("%1 %2").arg(modelData.machines).arg(modelData.status); tone: modelData.tone } }
        }
        Flow {
            id: buttons
            readonly property bool tight: width < 440      // shorter there: at most two lines
            readonly property int side: tight ? 7 : 11
            width: parent.width
            spacing: tight ? 4 : 6
            UButton { objectName: "send"; leftPadding: buttons.side; kind: "main"; text: qsTr("Send…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.send() }
            UButton { objectName: "runScript"; leftPadding: buttons.side; text: qsTr("Run script…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.runScript() }
            UButton { objectName: "terminal"; leftPadding: buttons.side; visible: pane.single; text: qsTr("Terminal…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.terminal() }
            UButton { objectName: "manage"; leftPadding: buttons.side; visible: pane.single; text: buttons.tight ? qsTr("Services…") : qsTr("Services and logs…"); Accessible.name: qsTr("Services and logs…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.manage() }
            UButton { id: results; objectName: "results"; leftPadding: buttons.side; text: qsTr("Results"); menu: true; onClicked: past.popup(results, 0, results.height + 2) }
            UButton { id: more; objectName: "more"; leftPadding: 5; glyph: UIcon.More; Accessible.name: qsTr("More actions"); onClicked: pane.menuAsked(more, 0, more.height + 2) }
        }
        StaleNote { visible: pane.single && text !== ""; what: pane.desk.chosenText; text: pane.one.stale; onAgain: pane.one.ask() }
        UText { objectName: "whyNot"; width: parent.width; visible: text !== ""; text: pane.desk.whyNot; font.pixelSize: Theme.small; color: Theme.muted }
    }
    UMenu {
        id: past
        property var all: []
        onAboutToShow: all = pane.desk.results()
        UMenuItem { text: qsTr("None yet"); enabled: false; visible: past.all.length === 0; height: visible ? implicitHeight : 0 }
        Instantiator {
            model: past.all
            delegate: UMenuItem { required property var modelData; text: modelData.text; onTriggered: pane.desk.showResults(modelData.command) }
            onObjectAdded: (at, item) => past.insertItem(at + 1, item as UMenuItem)
            onObjectRemoved: (at, item) => past.removeItem(item as UMenuItem)
        }
    }
    Rectangle { anchors { top: head.bottom; topMargin: 9 } visible: !pane.single; width: parent.width; height: 1; color: Theme.line }
    UChoice {
        id: tabs
        objectName: "tabs"
        visible: pane.single
        anchors { top: head.bottom; topMargin: 6 }
        width: parent.width
        name: qsTr("About this machine")
        readonly property var shown: [MachineDetail.Summary, MachineDetail.Software, MachineDetail.Compliance, ...(pane.one.accounts.told ? [MachineDetail.Accounts] : []), MachineDetail.History, ...(pane.one.vms.total > 0 ? [MachineDetail.Vms] : [])]
        options: shown.map(tab => [qsTr("Summary"), qsTr("Software"), pane.one.failing > 0 ? qsTr("Compliance (%1)").arg(pane.one.failing) : qsTr("Compliance"), qsTr("Accounts"), qsTr("History"), qsTr("Virtual machines")][tab])
        current: shown.indexOf(pane.one.tab)
        onPicked: at => pane.one.tab = shown[at]
    }
    Flickable {
        id: page
        visible: pane.single
        anchors { left: parent.left; right: parent.right; top: tabs.bottom; bottom: parent.bottom }
        clip: true
        contentHeight: part.implicitHeight + 12
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Loader {
            id: part
            width: page.width
            sourceComponent: [summary, software, compliance, people, history, virtuals][pane.one.tab]
            onSourceComponentChanged: page.contentY = 0
        }
    }
    Component { id: summary; MachineSummary { one: pane.one } }
    Component { id: software; MachineSoftware { one: pane.one } }
    Component { id: compliance; MachineCompliance { one: pane.one } }
    Component { id: people; MachineAccountsView { accounts: pane.one.accounts; why: pane.desk.whyNot } }
    Component { id: history; MachineChanges { one: pane.one } }
    Component { id: virtuals; MachineVmsView { vms: pane.one.vms; why: pane.desk.whyNot } }
}
