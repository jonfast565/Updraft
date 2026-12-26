pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One script that runs by itself: when, where it stands, and its runs or its machines.
Item {
    id: pane
    required property SchedulesDesk desk
    readonly property bool shown: desk.chosen !== ""
    Column {
        id: head
        visible: pane.shown
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        UText { objectName: "scheduleTitle"; width: parent.width; text: pane.desk.title; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UBadge { objectName: "scheduleStatus"; text: pane.desk.status; tone: pane.desk.tone }
        UText { objectName: "scheduleCaution"; width: parent.width; visible: text !== ""; text: pane.desk.caution; color: Theme.tones[5] }
        Flow {
            width: parent.width
            spacing: 8
            Repeater {
                model: pane.desk.acts
                UButton { required property var modelData; objectName: "scheduleAct" + modelData.op; text: modelData.text; enabled: modelData.on; why: modelData.why; onClicked: pane.desk.act(modelData.op) }
            }
            UButton { objectName: "scheduleAgain"; text: qsTr("Send again…"); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.sendAgain() }
        }
        UText { objectName: "scheduleNote"; width: parent.width; visible: text !== ""; text: pane.desk.note; color: Theme.muted; font.pixelSize: Theme.small }
        Column {
            x: -Theme.pad
            width: parent.width + 2 * Theme.pad
            Repeater { model: pane.desk.facts; UFact { required name; required value; required property string key; width: pane.width } }
        }
        UChoice { objectName: "scheduleTabs"; part: "scheduleTab"; x: -8; name: qsTr("Show"); options: pane.desk.tabs; current: pane.desk.tab; onPicked: index => pane.desk.tab = index }
    }
    Item {
        id: page
        visible: pane.shown
        anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: parent.bottom }
        Rectangle { width: parent.width; height: 1; color: Theme.line }
        UText { objectName: "scheduleBlank"; visible: text !== ""; x: Theme.pad; y: 10; width: parent.width - 2 * x; text: pane.desk.blank; color: Theme.muted }
        Item {
            anchors { fill: parent; topMargin: 1 }
            visible: pane.desk.tab === SchedulesDesk.Runs && pane.desk.blank === ""
            UList {
                id: runs
                objectName: "scheduleRuns"
                height: parent.height
                width: Math.max(200, Math.min(280, parent.width * 0.42))
                bottomMargin: 0
                name: qsTr("Runs")
                model: pane.desk.runs
                chosen: pane.desk.run
                onPicked: key => pane.desk.run = key
                delegate: UListRow { required text; required line; required tone; required property string when; objectName: "run-" + key; end: when; selected: key === (ListView.view as UList)?.chosen }
            }
            Rectangle { x: runs.width; width: 1; height: parent.height; color: Theme.line }
            UText { id: about; objectName: "runAbout"; visible: text !== ""; anchors { left: runs.right; leftMargin: 10; right: parent.right; rightMargin: Theme.pad; top: parent.top; topMargin: 6 } text: pane.desk.about; color: Theme.muted; font.pixelSize: Theme.small }
            OutputText { anchors { left: runs.right; leftMargin: 10; right: parent.right; rightMargin: Theme.pad; top: about.visible ? about.bottom : parent.top; topMargin: 6; bottom: parent.bottom; bottomMargin: 8 } feed: pane.desk.feed }
        }
        UList {
            objectName: "scheduleMachines"
            property string cursor
            anchors { fill: parent; topMargin: 1 }
            visible: pane.desk.tab === SchedulesDesk.Machines && pane.desk.blank === ""
            name: qsTr("Machines")
            model: pane.desk.machines
            chosen: cursor
            onPicked: key => cursor = key
            Keys.onPressed: event => {
                if (event.matches(StandardKey.SelectAll)) pane.desk.toggleAll();
                else if (event.key === Qt.Key_Space) pane.desk.toggle(cursor);
                else return;
                event.accepted = true;
            }
            delegate: UListRow {
                id: row
                required text
                required line
                required tone
                required property bool marked
                objectName: "scheduled-" + key
                selected: key === (ListView.view as UList)?.chosen
                lead: UTick { objectName: "tickScheduled-" + row.key; text: qsTr("Choose %1").arg(row.text); on: row.marked; onClicked: pane.desk.toggle(row.key) }
            }
        }
    }
    UEmpty {
        objectName: "noSchedules"
        anchors.fill: parent
        visible: !pane.shown
        glyph: pane.desk.state === SchedulesDesk.Failed ? UIcon.Alert : pane.desk.state === SchedulesDesk.NoMatch ? UIcon.Search : UIcon.Clock
        title: pane.desk.emptyTitle
        text: pane.desk.emptyWords
        action: pane.desk.state === SchedulesDesk.Failed ? qsTr("Try again") : pane.desk.state === SchedulesDesk.NoMatch ? qsTr("Clear search") : ""
        onTriggered: pane.desk.state === SchedulesDesk.NoMatch ? pane.desk.search = "" : pane.desk.retry()
    }
}
