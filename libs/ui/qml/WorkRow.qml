import QtQuick
import Updraft.Style

// What is being done, and what the agent would take now: pause, resume, stop.
Column {
    id: row
    required property ProductPage page
    spacing: 14
    UText { objectName: "line"; width: parent.width; text: row.page.line; font.pixelSize: Theme.lead }
    Row {
        spacing: 8
        UButton { objectName: "resume"; kind: "main"; visible: row.page.holding; text: qsTr("Resume"); glyph: UIcon.Play; enabled: row.page.canResume; why: qsTr("It is still coming to a halt."); onClicked: row.page.resume() }
        UButton { objectName: "hold"; visible: !row.page.holding; text: qsTr("Pause"); glyph: UIcon.Pause; enabled: row.page.canPause; why: qsTr("It cannot hold at this step."); onClicked: row.page.pause() }
        UButton { objectName: "stop"; text: qsTr("Stop…"); enabled: row.page.canStop; why: qsTr("It cannot be cut short safely at this step."); onClicked: row.page.begin(ProductPage.Stop) }
    }
}
