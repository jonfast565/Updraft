pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One command that was sent: how it went, and sending it once more.
Item {
    id: pane
    required property CommandsDesk desk
    Column {
        id: about
        visible: pane.desk.chosen !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        UText { objectName: "commandTitle"; width: parent.width; text: pane.desk.title; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UBadge { objectName: "commandStatus"; text: pane.desk.status; tone: pane.desk.tone }
        UText { objectName: "caution"; width: parent.width; visible: text !== ""; text: pane.desk.caution; color: Theme.tones[5] }
        Flow {
            width: parent.width
            spacing: 8
            UButton { objectName: "results"; kind: "main"; text: qsTr("Results"); onClicked: pane.desk.showResults() }
            UButton { objectName: "showSchedule"; visible: pane.desk.hasSchedule; text: qsTr("Schedule"); Accessible.name: qsTr("Show its schedule"); onClicked: pane.desk.showSchedule() }
            UButton { objectName: "sendAgain"; visible: pane.desk.mayRepeat; text: qsTr("Send again…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.sendAgain() }
            UButton { objectName: "retryFailed"; visible: pane.desk.mayRetry; text: qsTr("Retry failed…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.retryFailed() }
            UButton { objectName: "rollBackCommand"; visible: pane.desk.mayRollBack; text: qsTr("Roll back…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.askToRollBack() }
            UButton { objectName: "stopAutomation"; visible: pane.desk.automatic; text: qsTr("Stop automation"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.stopAutomation() }
        }
        UText { width: parent.width; visible: text !== ""; text: pane.desk.whyNot; color: Theme.muted; font.pixelSize: Theme.small }
        Column {
            x: -Theme.pad
            width: parent.width + 2 * Theme.pad
            Repeater { model: pane.desk.facts; UFact { required name; required value; required property string key; width: pane.width } }
        }
    }
    CommandResults { visible: pane.desk.chosen !== "" && pane.desk.hasOutput; anchors { left: parent.left; right: parent.right; top: about.bottom; topMargin: 10; bottom: parent.bottom } results: pane.desk.output }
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
