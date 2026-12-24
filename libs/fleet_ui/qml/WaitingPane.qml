pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One command that waits for a second person.
Item {
    id: pane
    required property CommandsDesk desk
    Column {
        visible: pane.desk.chosenWaiting !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        UText { objectName: "waitingTitle"; width: parent.width; text: pane.desk.waitingTitle; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UBadge { objectName: "waitingLine"; text: pane.desk.waitingLine; tone: pane.desk.waitingTone }
        UButton { objectName: "review"; kind: "main"; text: qsTr("Review…"); onClicked: pane.desk.review() }
        Column {
            x: -Theme.pad
            width: parent.width + 2 * Theme.pad
            Repeater { model: pane.desk.waitingFacts; UFact { required name; required value; required property string key; width: pane.width } }
        }
    }
    UEmpty { objectName: "noneWaiting"; anchors.fill: parent; visible: pane.desk.chosenWaiting === ""; glyph: UIcon.Check; title: qsTr("Nothing waits for a second signature") }
}
