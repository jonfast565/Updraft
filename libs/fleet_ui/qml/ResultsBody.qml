pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// Combined results with their search, filters and tabs: all of the results window, and a tab of the script editor.
Item {
    id: view
    required property ResultsBoard board
    property bool within: false      // in a window that has said already what it is about
    readonly property bool shown: board.state === ResultsBoard.Shown
    function find(): void {
        search.forceActiveFocus(Qt.ShortcutFocusReason);
    }

    UBanner {
        id: said
        objectName: "resultsSaid"
        width: parent.width
        visible: text !== ""
        text: view.board.said
        tone: view.board.saidTone
        onDismissed: view.board.forgetSaid()
    }
    Column {
        id: head
        anchors {
            left: parent.left
            right: parent.right
            top: said.visible ? said.bottom : parent.top
            leftMargin: Theme.pad
            rightMargin: Theme.pad
        }
        topPadding: 10
        spacing: 8
        UText {
            objectName: "resultsTitle"
            visible: !view.within
            width: parent.width
            text: view.board.title
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        UBadge {
            objectName: "resultsProgress"
            visible: text !== ""
            text: view.board.progress
            tone: view.board.progressTone
        }
        Item {
            width: parent.width
            height: Theme.control
            UField {
                id: search
                objectName: "resultsSearch"
                width: Math.min(300, acts.x - picks.width - 16)
                text: view.board.search
                placeholderText: qsTr("Search names and all output")
                Accessible.name: qsTr("Search the results")
                onTextEdited: view.board.search = text
            }
            Row {
                id: picks
                x: search.width + 8
                spacing: 8
                USelect {
                    objectName: "resultsOutcome"
                    width: 150
                    model: view.board.outcomes
                    currentIndex: view.board.outcome
                    Accessible.name: qsTr("Outcome")
                    onActivated: index => view.board.outcome = index
                }
                USelect {
                    objectName: "resultsRing"
                    visible: view.board.rings.length > 0
                    width: 150
                    model: view.board.rings
                    currentIndex: view.board.ring
                    Accessible.name: qsTr("Ring")
                    onActivated: index => view.board.ring = index
                }
            }
            Row {
                id: acts
                anchors.right: parent.right
                spacing: 8
                UButton {
                    objectName: "resultsCopy"
                    text: qsTr("Copy")
                    Accessible.name: qsTr("Copy these results")
                    enabled: view.board.canSave
                    why: qsTr("There is nothing to copy.")
                    onClicked: view.board.copy()
                }
                UButton {
                    objectName: "resultsSave"
                    text: qsTr("Save…")
                    Accessible.name: qsTr("Save these results to a file")
                    enabled: view.board.canSave
                    why: qsTr("There is nothing to save.")
                    onClicked: view.board.save()
                }
            }
        }
        Item {
            visible: view.board.sealNote !== ""
            width: parent.width
            height: Math.max(seal.height, unlock.visible ? unlock.height : 0)
            ToneNote {
                id: seal
                objectName: "resultsSeal"
                width: parent.width - (unlock.visible ? unlock.width + 12 : 0)
                anchors.verticalCenter: parent.verticalCenter
                text: view.board.sealNote
                tone: view.board.sealTone
            }
            UButton {
                id: unlock
                objectName: "resultsOpenKey"
                visible: view.board.locked
                anchors.right: parent.right
                text: qsTr("Open with key…")
                onClicked: view.board.openKey()
            }
        }
        ToneNote {
            objectName: "resultsNote"
            width: parent.width
            text: view.board.note
            tone: view.board.noteTone
        }
        UChoice {
            objectName: "resultsTabs"
            beyond: Theme.pad
            visible: view.shown
            x: -8
            name: qsTr("Show")
            options: view.board.tabs
            current: view.board.tab
            onPicked: index => view.board.tab = index
        }
    }
    Item {
        id: page
        visible: view.shown
        anchors {
            left: parent.left
            right: parent.right
            top: head.bottom
            bottom: parent.bottom
            topMargin: 8
        }
        PlainPane {
            objectName: "resultsSummary"
            anchors {
                fill: parent
                leftMargin: Theme.pad
                rightMargin: Theme.pad
                bottomMargin: 10
            }
            visible: view.board.tab === ResultsBoard.Summary
            text: view.board.summary
            name: qsTr("Summary of the results")
        }
        ResultGroups {
            anchors.fill: parent
            visible: view.board.tab === ResultsBoard.Groups
            board: view.board
        }
        CellTable {
            id: machines
            objectName: "resultsMachines"
            visible: view.board.tab === ResultsBoard.Machines
            width: parent.width
            height: edge.size
            name: qsTr("Results per machine")
            columns: view.board.machineColumns
            rows: view.board.machines
            chosen: view.board.machine
            sort: view.board.machineSort
            down: view.board.machineDown
            toned: 1
            onPicked: key => view.board.machine = key
            onSortAsked: column => view.board.sortMachines(column)
        }
        UGrip {
            id: edge
            objectName: "resultsEdge"
            visible: machines.visible
            flat: true
            keptAs: "results-machines"
            about: qsTr("Height of the machines")
            at: machines.height + 3
            standard: page.height * 0.5
            least: 90
            most: Math.max(standard, page.height - 90)
        }
        PlainPane {
            objectName: "resultsOutput"
            visible: machines.visible
            anchors {
                left: parent.left
                right: parent.right
                top: machines.bottom
                bottom: parent.bottom
                leftMargin: Theme.pad
                rightMargin: Theme.pad
                topMargin: 8
                bottomMargin: 10
            }
            text: view.board.machineText
            about: view.board.machine
            name: qsTr("Output of the machine")
        }
        CellTable {
            objectName: "resultsValues"
            visible: view.board.tab === ResultsBoard.Values
            anchors.fill: parent
            name: qsTr("One value per machine")
            columns: view.board.valueColumns
            rows: view.board.values
            sort: view.board.valueSort
            down: view.board.valueDown
            onSortAsked: column => view.board.sortValues(column)
        }
    }
    UEmpty {
        objectName: "resultsEmpty"
        anchors {
            left: parent.left
            right: parent.right
            top: head.bottom
            bottom: parent.bottom
        }
        visible: !view.shown
        glyph: view.board.state === ResultsBoard.Failed ? UIcon.Alert : view.board.state === ResultsBoard.NoMatch ? UIcon.Search : UIcon.Clock
        title: view.board.words
        text: view.board.detail
        action: view.board.state === ResultsBoard.NoMatch ? qsTr("Clear filters") : ""
        onTriggered: view.board.clearFilters()
    }
}
