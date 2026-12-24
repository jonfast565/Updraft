pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One command that was sent: how it went, and sending it once more.
Item {
    id: pane
    required property CommandsDesk desk
    Column {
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
            UButton { objectName: "sendAgain"; visible: pane.desk.mayRepeat; text: qsTr("Send again…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.sendAgain() }
            UButton { objectName: "retryFailed"; visible: pane.desk.mayRetry; text: qsTr("Retry failed…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.retryFailed() }
            UButton { objectName: "rollBackCommand"; visible: pane.desk.mayRollBack; text: qsTr("Roll back…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.askToRollBack() }
        }
        UText { width: parent.width; visible: text !== ""; text: pane.desk.whyNot; color: Theme.muted; font.pixelSize: Theme.small }
        Column {
            x: -Theme.pad
            width: parent.width + 2 * Theme.pad
            Repeater { model: pane.desk.facts; UFact { required name; required value; required property string key; width: pane.width } }
        }
    }
    UEmpty { objectName: "noCommands"; anchors.fill: parent; visible: pane.desk.chosen === ""; glyph: UIcon.Rollout; title: qsTr("No commands sent yet") }
}
