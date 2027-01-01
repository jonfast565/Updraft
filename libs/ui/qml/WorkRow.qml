import QtQuick
import Updraft.Style

// What is being done, and what the agent would take now: pause, resume, stop.
Column {
    id: row
    objectName: "work"
    required property ProductPage page
    spacing: 8
    // It appears where "Install now" was: the second half of a double click must not pause what the first one started.
    property double since: 0
    property int still: 500
    function settled(): bool {
        return Date.now() - since > still;
    }
    onVisibleChanged: {
        if (visible) {
            since = Date.now();
        }
    }
    UText {
        objectName: "line"
        width: parent.width
        visible: text !== ""
        text: row.page.line
        font.pixelSize: Theme.body
    }
    UBar {
        objectName: "bar"
        width: parent.width
        visible: row.page.progress >= 0
        value: row.page.progress
        name: row.page.files ? qsTr("This operation") : qsTr("This package")
    }
    UText {
        objectName: "allLine"
        width: parent.width
        visible: text !== ""
        text: row.page.overallLine
        color: Theme.muted
    }
    UBar {
        objectName: "allBar"
        width: parent.width
        visible: row.page.overall >= 0
        value: row.page.overall
        name: row.page.files ? qsTr("All operations") : qsTr("All packages")
    }
    Row {
        spacing: 8
        UButton {
            objectName: "resume"
            kind: "main"
            visible: row.page.holding
            text: qsTr("Resume")
            glyph: UIcon.Play
            enabled: row.page.canResume
            why: qsTr("It is still stopping.")
            onClicked: row.page.resume()
        }
        UButton {
            objectName: "hold"
            visible: !row.page.holding
            text: qsTr("Pause")
            glyph: UIcon.Pause
            enabled: row.page.canPause
            why: qsTr("It can't pause at this step.")
            onClicked: {
                if (row.settled()) {
                    row.page.pause();
                }
            }
        }
        UButton {
            objectName: "stop"
            text: qsTr("Stop…")
            enabled: row.page.canStop
            why: qsTr("It can't be stopped safely at this step.")
            onClicked: {
                if (row.settled()) {
                    row.page.begin(ProductPage.Stop);
                }
            }
        }
    }
}
