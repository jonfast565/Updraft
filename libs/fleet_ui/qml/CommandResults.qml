pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The machines a command ran on, and what the chosen one printed.
Item {
    id: view
    required property CommandOutput results
    readonly property bool shown: results.state === CommandOutput.Shown
    Rectangle { width: parent.width; height: 1; color: Theme.line }
    UList {
        id: list
        objectName: "resultMachines"
        visible: view.shown
        anchors { top: parent.top; topMargin: 1; bottom: parent.bottom }
        width: Math.max(150, Math.min(220, parent.width * 0.32))
        bottomMargin: 0
        name: qsTr("Machines")
        model: view.results.machines
        chosen: view.results.chosen
        onPicked: key => view.results.chosen = key
        delegate: UListRow { required text; required line; required tone; objectName: "result-" + key; selected: key === (ListView.view as UList)?.chosen }
    }
    Rectangle { visible: view.shown; x: list.width; width: 1; height: parent.height; color: Theme.line }
    UText { id: about; objectName: "resultAbout"; visible: view.shown && text !== ""; anchors { left: list.right; leftMargin: 10; right: parent.right; rightMargin: Theme.pad; top: parent.top; topMargin: 6 } text: view.results.about; color: Theme.muted; font.pixelSize: Theme.small }
    OutputText { visible: view.shown; anchors { left: list.right; leftMargin: 10; right: parent.right; rightMargin: Theme.pad; top: about.visible ? about.bottom : parent.top; topMargin: 6; bottom: parent.bottom; bottomMargin: 8 } feed: view.results.feed }
    UEmpty {
        objectName: "noResults"
        anchors.fill: parent
        visible: !view.shown
        glyph: view.results.state === CommandOutput.Failed ? UIcon.Alert : UIcon.Computer
        title: view.results.title
        text: view.results.words
        action: view.results.state === CommandOutput.Failed ? qsTr("Try again") : ""
        onTriggered: view.results.retry()
    }
}
