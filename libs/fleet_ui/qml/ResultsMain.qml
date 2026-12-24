pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// What a push, or a staged rollout, came to on all its machines.
T.ApplicationWindow {
    id: win
    required property ResultsBoard board
    readonly property bool shown: board.state === ResultsBoard.Shown
    title: board.title === qsTr("Results") ? board.title : qsTr("%1 – Results").arg(board.title)
    width: 980
    height: 700
    minimumWidth: 720
    minimumHeight: 440
    color: Theme.page
    font.pixelSize: Theme.body
    Shortcut { sequences: [StandardKey.Close]; onActivated: win.close() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: search.forceActiveFocus(Qt.ShortcutFocusReason) }
    Shortcut { sequences: [StandardKey.Save]; enabled: win.board.canSave; onActivated: win.board.save() }

    UBanner { id: said; objectName: "resultsSaid"; width: parent.width; visible: text !== ""; text: win.board.said; tone: win.board.saidTone; onDismissed: win.board.forgetSaid() }
    Column {
        id: head
        anchors { left: parent.left; right: parent.right; top: said.visible ? said.bottom : parent.top; leftMargin: Theme.pad; rightMargin: Theme.pad }
        topPadding: 10
        spacing: 8
        UText { objectName: "resultsTitle"; width: parent.width; text: win.board.title; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UBadge { objectName: "resultsProgress"; visible: text !== ""; text: win.board.progress; tone: win.board.progressTone }
        Item {
            width: parent.width
            height: Theme.control
            UField { id: search; objectName: "resultsSearch"; width: Math.min(300, acts.x - picks.width - 16); text: win.board.search; placeholderText: qsTr("Search names and all output"); Accessible.name: qsTr("Search the results"); onTextEdited: win.board.search = text }
            Row {
                id: picks
                x: search.width + 8
                spacing: 8
                USelect { objectName: "resultsOutcome"; width: 150; model: win.board.outcomes; currentIndex: win.board.outcome; Accessible.name: qsTr("Outcome"); onActivated: index => win.board.outcome = index }
                USelect { objectName: "resultsRing"; visible: win.board.rings.length > 0; width: 150; model: win.board.rings; currentIndex: win.board.ring; Accessible.name: qsTr("Ring"); onActivated: index => win.board.ring = index }
            }
            Row {
                id: acts
                anchors.right: parent.right
                spacing: 8
                UButton { objectName: "resultsCopy"; text: qsTr("Copy"); Accessible.name: qsTr("Copy these results"); enabled: win.board.canSave; why: qsTr("There is nothing to copy."); onClicked: win.board.copy() }
                UButton { objectName: "resultsSave"; text: qsTr("Save…"); Accessible.name: qsTr("Save these results to a file"); enabled: win.board.canSave; why: qsTr("There is nothing to save."); onClicked: win.board.save() }
            }
        }
        Item {
            visible: win.board.sealNote !== ""
            width: parent.width
            height: Math.max(seal.height, unlock.visible ? unlock.height : 0)
            ToneNote { id: seal; objectName: "resultsSeal"; width: parent.width - (unlock.visible ? unlock.width + 12 : 0); anchors.verticalCenter: parent.verticalCenter; text: win.board.sealNote; tone: win.board.sealTone }
            UButton { id: unlock; objectName: "resultsOpenKey"; visible: win.board.locked; anchors.right: parent.right; text: qsTr("Open with key…"); onClicked: win.board.openKey() }
        }
        ToneNote { objectName: "resultsNote"; width: parent.width; text: win.board.note; tone: win.board.noteTone }
        UChoice { objectName: "resultsTabs"; visible: win.shown; x: -8; name: qsTr("Show"); options: win.board.tabs; current: win.board.tab; onPicked: index => win.board.tab = index }
    }
    Item {
        id: page
        visible: win.shown
        anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: parent.bottom; topMargin: 8 }
        PlainPane { objectName: "resultsSummary"; anchors { fill: parent; leftMargin: Theme.pad; rightMargin: Theme.pad; bottomMargin: 10 } visible: win.board.tab === ResultsBoard.Summary; text: win.board.summary; name: qsTr("Summary of the results") }
        ResultGroups { anchors.fill: parent; visible: win.board.tab === ResultsBoard.Groups; board: win.board }
        CellTable {
            id: machines
            objectName: "resultsMachines"
            visible: win.board.tab === ResultsBoard.Machines
            width: parent.width
            height: parent.height * 0.5
            name: qsTr("Results per machine")
            columns: win.board.machineColumns
            rows: win.board.machines
            chosen: win.board.machine
            sort: win.board.machineSort
            down: win.board.machineDown
            toned: 1
            onPicked: key => win.board.machine = key
            onSortAsked: column => win.board.sortMachines(column)
        }
        PlainPane { objectName: "resultsOutput"; visible: machines.visible; anchors { left: parent.left; right: parent.right; top: machines.bottom; bottom: parent.bottom; leftMargin: Theme.pad; rightMargin: Theme.pad; topMargin: 8; bottomMargin: 10 } text: win.board.machineText; about: win.board.machine; name: qsTr("Output of the machine") }
        CellTable {
            objectName: "resultsValues"
            visible: win.board.tab === ResultsBoard.Values
            anchors.fill: parent
            name: qsTr("One value per machine")
            columns: win.board.valueColumns
            rows: win.board.values
            sort: win.board.valueSort
            down: win.board.valueDown
            onSortAsked: column => win.board.sortValues(column)
        }
    }
    UEmpty {
        objectName: "resultsEmpty"
        anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: parent.bottom }
        visible: !win.shown
        glyph: win.board.state === ResultsBoard.Failed ? UIcon.Alert : win.board.state === ResultsBoard.NoMatch ? UIcon.Search : UIcon.Clock
        title: win.board.words
        text: win.board.detail
        action: win.board.state === ResultsBoard.NoMatch ? qsTr("Clear filters") : ""
        onTriggered: win.board.clearFilters()
    }
}
