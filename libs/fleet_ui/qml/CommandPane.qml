pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// One command that was sent: how it went, and sending it once more.
Item {
    id: pane
    required property CommandsDesk desk
    readonly property bool split: desk.chosen !== "" && (desk.hasOutput || desk.hasTransfers)
    UGrip {
        id: edge
        objectName: "commandEdge"
        visible: pane.split
        flat: true
        keptAs: "command-facts"
        about: qsTr("Height of the facts")
        at: scroller.height
        standard: head.height
        least: 60
        most: Math.max(least, Math.min(standard, pane.height - 100))
    }
    Flickable {
        id: scroller
        visible: pane.desk.chosen !== ""
        width: parent.width
        height: pane.split ? edge.size : parent.height
        contentHeight: head.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: head
            x: Theme.pad
            width: scroller.width - 2 * x
            topPadding: 10
            spacing: 8
            UText {
                objectName: "commandTitle"
                width: parent.width
                text: pane.desk.title
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            UBadge {
                objectName: "commandStatus"
                text: pane.desk.status
                tone: pane.desk.tone
            }
            UText {
                objectName: "caution"
                width: parent.width
                visible: text !== ""
                text: pane.desk.caution
                color: Theme.tones[5]
            }
            Flow {
                width: parent.width
                spacing: 8
                UButton {
                    objectName: "results"
                    visible: !pane.desk.hasTransfers     // they are below
                    kind: "main"
                    text: qsTr("Results")
                    onClicked: pane.desk.showResults()
                }
                UButton {
                    objectName: "showSchedule"
                    visible: pane.desk.hasSchedule
                    text: qsTr("Schedule")
                    Accessible.name: qsTr("Show its schedule")
                    onClicked: pane.desk.showSchedule()
                }
                UButton {
                    objectName: "sendAgain"
                    visible: pane.desk.mayRepeat
                    text: qsTr("Send again…")
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.sendAgain()
                }
                UButton {
                    objectName: "retryFailed"
                    visible: pane.desk.mayRetry
                    text: qsTr("Retry failed…")
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.retryFailed()
                }
                UButton {
                    objectName: "rollBackCommand"
                    visible: pane.desk.mayRollBack
                    text: qsTr("Roll back…")
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.askToRollBack()
                }
                UButton {
                    objectName: "stopAutomation"
                    visible: pane.desk.automatic
                    text: qsTr("Stop automation")
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.stopAutomation()
                }
            }
            UText {
                width: parent.width
                visible: text !== ""
                text: pane.desk.whyNot
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Column {
                x: -Theme.pad
                width: parent.width + 2 * Theme.pad
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Repeater {
                    model: pane.desk.facts
                    UFact {
                        required name
                        required value
                        required property string key
                        width: pane.width
                    }
                }
            }
        }
    }
    CommandResults {
        visible: pane.split && !pane.desk.hasTransfers
        anchors {
            left: parent.left
            right: parent.right
            top: scroller.bottom
            topMargin: -1       // its line is that of the last fact
            bottom: parent.bottom
        }
        results: pane.desk.output
    }
    TransfersPane {
        visible: pane.split && pane.desk.hasTransfers
        anchors {
            left: parent.left
            right: parent.right
            top: scroller.bottom
            bottom: parent.bottom
        }
        desk: pane.desk.transfers
    }
    UEmpty {
        objectName: "noCommands"
        anchors.fill: parent
        visible: pane.desk.chosen === ""
        glyph: pane.desk.state === CommandsDesk.Failed ? UIcon.Alert : pane.desk.state === CommandsDesk.NoMatch ? UIcon.Search : UIcon.Rollout
        title: pane.desk.emptyTitle
        text: pane.desk.emptyWords
        action: pane.desk.state === CommandsDesk.Failed ? qsTr("Try again") : pane.desk.state === CommandsDesk.NoMatch ? qsTr("Clear search") : ""
        onTriggered: pane.desk.state === CommandsDesk.NoMatch ? pane.desk.search = "" : pane.desk.retry()
    }
}
