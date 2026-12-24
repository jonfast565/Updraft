pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The virtual machines on this host. The buttons are about those ticked, and say how many they reach.
Column {
    id: view
    required property MachineVms vms
    required property string why       // the role does not allow it
    component Entry: UListRow {
        id: entry
        required property string name
        required property bool ticked
        signal wanted
        required line
        width: view.width
        focusPolicy: Qt.TabFocus
        text: name
        selected: ticked
        ring: visualFocus
        onClicked: wanted()
        Keys.onReturnPressed: wanted()
    }
    GroupHeading { text: view.vms.total > view.vms.rows.count ? qsTr("%1 of %2 listed").arg(view.vms.rows.count).arg(view.vms.total) : qsTr("Made by this agent") }
    Repeater {
        model: view.vms.rows
        Entry {
            id: vm
            objectName: "vm-" + key
            lead: UTick { text: qsTr("Tick %1").arg(vm.name); on: vm.ticked; onClicked: view.vms.toggle(vm.key) }
            onWanted: view.vms.choose(key)
        }
    }
    Flow {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 8
        spacing: 6
        Repeater {
            model: view.vms.acts
            UButton { required property var modelData; objectName: "vmAct" + modelData.op; text: modelData.text; enabled: modelData.on && view.why === ""; why: view.why !== "" ? view.why : modelData.why; onClicked: view.vms.act(modelData.op) }
        }
        UButton { objectName: "picture"; text: qsTr("Picture"); enabled: view.vms.pictures && view.why === ""; why: view.why !== "" ? view.why : qsTr("Tick one that may be running."); onClicked: view.vms.picture() }
    }
    GroupHeading { visible: view.vms.one !== ""; text: qsTr("Snapshots of %1").arg(view.vms.one) }
    UText { visible: text !== ""; x: Theme.pad; width: parent.width - 2 * x; bottomPadding: 4; text: view.vms.snapshotNote; font.pixelSize: Theme.small; color: Theme.muted }
    Repeater { model: view.vms.snapshots; Entry { objectName: "snapshot-" + key; onWanted: view.vms.chooseSnapshot(key) } }
    Flow {
        visible: view.vms.one !== "" && view.vms.snapshotable
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 8
        spacing: 6
        UButton { objectName: "newSnapshot"; text: qsTr("New snapshot…"); enabled: view.why === ""; why: view.why; onClicked: take.open() }
        UButton { objectName: "revert"; text: qsTr("Revert…"); enabled: view.vms.snapshot !== "" && view.why === ""; why: view.why !== "" ? view.why : qsTr("Choose a snapshot first."); onClicked: view.vms.revert() }
        UButton { objectName: "dropSnapshot"; text: qsTr("Delete…"); enabled: view.vms.snapshot !== "" && view.why === ""; why: view.why !== "" ? view.why : qsTr("Choose a snapshot first."); onClicked: view.vms.drop() }
    }
    USheet {
        id: take
        objectName: "snapshotSheet"
        readonly property string problem: visible ? view.vms.nameProblem(called.text) : ""
        title: qsTr("New snapshot of %1").arg(view.vms.one)
        verb: qsTr("Take it")
        first: called
        ready: problem === ""
        onAboutToShow: called.text = view.vms.suggestedName()
        onAccepted: view.vms.take(called.text)
        FormField { width: parent.width; label: qsTr("Name"); problem: take.problem; UField { id: called; objectName: "snapshotName"; width: parent.width; wrong: take.problem !== ""; Accessible.name: qsTr("Name"); onAccepted: if (take.ready) take.accept() } }
    }
}
