pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The machines a command ran on, and what the chosen one printed.
Item {
    id: view
    required property CommandOutput results
    readonly property bool shown: results.state === CommandOutput.Shown
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    UText {
        id: heading
        objectName: "resultHeading"
        visible: view.shown && text !== ""
        x: Theme.pad
        y: 7
        width: list.width - 2 * x
        text: view.results.heading
        color: Theme.muted
        font.pixelSize: Theme.small
        font.weight: Font.DemiBold
    }
    UList {
        id: list
        objectName: "resultMachines"
        visible: view.shown
        anchors {
            top: heading.visible ? heading.bottom : parent.top
            topMargin: heading.visible ? 4 : 1
            bottom: parent.bottom
        }
        width: edge.size
        bottomMargin: 0
        name: heading.visible ? heading.text : qsTr("Machines")
        model: view.results.machines
        chosen: view.results.chosen
        onPicked: key => view.results.chosen = key
        delegate: UListRow {
            required text
            required line
            required tone
            required property string when
            end: when
            objectName: "result-" + key
            selected: key === (ListView.view as UList)?.chosen
        }
    }
    Rectangle {
        visible: view.shown
        x: list.width
        width: 1
        height: parent.height
        color: Theme.line
    }
    UGrip {
        id: edge
        objectName: "resultMachinesEdge"
        visible: view.shown
        keptAs: "result-machines"
        about: qsTr("Width of the machines")
        at: list.width
        standard: heading.text !== "" ? Math.max(200, Math.min(280, view.width * 0.4)) : Math.max(150, Math.min(220, view.width * 0.32))
        most: Math.max(standard, view.width - 180)
    }
    UText {
        id: told
        objectName: "resultAbout"
        visible: view.shown && text !== ""
        anchors {
            left: list.right
            leftMargin: 10
            right: parent.right
            rightMargin: Theme.pad
            top: parent.top
            topMargin: 6
        }
        text: view.results.about
        color: Theme.muted
        font.pixelSize: Theme.small
    }
    OutputText {
        visible: view.shown
        anchors {
            left: list.right
            leftMargin: 10
            right: parent.right
            rightMargin: Theme.pad
            top: told.visible ? told.bottom : parent.top
            topMargin: 6
            bottom: parent.bottom
            bottomMargin: 8
        }
        feed: view.results.feed
    }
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
