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
    GroupHeading {
        visible: pools.count > 0
        text: qsTr("Build pools")
    }
    Repeater {
        id: pools
        model: view.vms.pools.rows
        Item {
            id: pool
            required property string key
            required property string name
            required property string line
            required property string standing
            required property int tone
            required property string failed
            required property bool goes
            objectName: "pool-" + key
            width: view.width
            height: Math.max(told.height, pausing.height) + 12
            Column {
                id: told
                anchors {
                    left: parent.left
                    leftMargin: Theme.pad
                    right: pausing.left
                    rightMargin: 10
                    verticalCenter: parent.verticalCenter
                }
                UText {
                    width: parent.width
                    text: pool.name
                    font.weight: Font.DemiBold
                }
                Repeater {
                    model: [pool.line, pool.standing, pool.failed].filter(s => s !== "")
                    UText {
                        required property string modelData
                        width: told.width
                        text: modelData
                        font.pixelSize: Theme.small
                        color: modelData === pool.standing ? Theme.tones[pool.tone] : Theme.muted
                    }
                }
            }
            UButton {
                id: pausing
                objectName: "pausePool-" + pool.key
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                glyph: pool.goes ? UIcon.Pause : UIcon.Resume
                tip: pool.goes ? qsTr("Pause %1").arg(pool.name) : qsTr("Let %1 go on").arg(pool.name)
                enabled: view.why === ""
                why: view.why
                onClicked: view.vms.pools.pause(pool.key, pool.goes)
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    GroupHeading {
        visible: view.vms.total > 0 || view.vms.offers.length > 0
        text: view.vms.total > view.vms.rows.count ? qsTr("%1 of %2 listed").arg(view.vms.rows.count).arg(view.vms.total) : qsTr("Run by this agent")
    }
    Repeater {
        model: view.vms.rows
        Entry {
            id: vm
            objectName: "vm-" + key
            lead: UTick {
                text: qsTr("Tick %1").arg(vm.name)
                on: vm.ticked
                onClicked: view.vms.toggle(vm.key)
            }
            onWanted: view.vms.choose(key)
        }
    }
    Flow {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 8
        spacing: 4
        Repeater {
            model: view.vms.acts
            UButton {
                required property var modelData
                objectName: "vmAct" + modelData.op
                glyph: modelData.glyph
                tip: modelData.text
                text: modelData.reach
                enabled: modelData.on && view.why === ""
                why: view.why !== "" ? view.why : modelData.why
                onClicked: view.vms.act(modelData.op)
            }
        }
        UButton {
            objectName: "copyVm"
            glyph: UIcon.Copy
            tip: qsTr("Copy…")
            enabled: view.vms.whyNotCopy === "" && view.why === ""
            why: view.why !== "" ? view.why : view.vms.whyNotCopy
            onClicked: {
                view.vms.beginCopy();
                copying.open();
            }
        }
        UButton {
            objectName: "adoptVm"
            visible: view.vms.offers.length > 0
            glyph: UIcon.Add
            tip: qsTr("Take over…")
            enabled: view.why === ""
            why: view.why
            onClicked: adopting.open()
        }
        UButton {
            objectName: "openVmPage"
            visible: view.vms.pageHost !== ""
            glyph: UIcon.Screen
            tip: qsTr("Open in Proxmox…")
            enabled: view.why === ""
            why: view.why
            onClicked: page.open()
        }
        UButton {
            objectName: "picture"
            glyph: UIcon.Picture
            tip: qsTr("Picture")
            enabled: view.vms.pictures && view.why === ""
            why: view.why !== "" ? view.why : qsTr("Tick one that may be running.")
            onClicked: view.vms.picture()
        }
    }
    GroupHeading {
        visible: view.vms.one !== ""
        text: qsTr("Snapshots of %1").arg(view.vms.one)
    }
    UText {
        visible: text !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        bottomPadding: 4
        text: view.vms.snapshotNote
        font.pixelSize: Theme.small
        color: Theme.muted
    }
    Repeater {
        model: view.vms.snapshots
        Entry {
            objectName: "snapshot-" + key
            onWanted: view.vms.chooseSnapshot(key)
        }
    }
    Flow {
        visible: view.vms.one !== "" && view.vms.snapshotable
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 8
        spacing: 4
        UButton {
            objectName: "newSnapshot"
            glyph: UIcon.Camera
            tip: qsTr("New snapshot…")
            enabled: view.why === ""
            why: view.why
            onClicked: take.open()
        }
        UButton {
            objectName: "revert"
            glyph: UIcon.Rollback
            tip: qsTr("Revert…")
            enabled: view.vms.snapshot !== "" && view.why === ""
            why: view.why !== "" ? view.why : qsTr("Choose a snapshot first.")
            onClicked: view.vms.revert()
        }
        UButton {
            objectName: "dropSnapshot"
            glyph: UIcon.Trash
            tip: qsTr("Delete…")
            enabled: view.vms.snapshot !== "" && view.why === ""
            why: view.why !== "" ? view.why : qsTr("Choose a snapshot first.")
            onClicked: view.vms.drop()
        }
    }
    USheet {
        id: copying
        objectName: "copySheet"
        readonly property VmCopy form: view.vms.copy
        title: qsTr("Copy %1").arg(form.original)
        words: qsTr("It has to be shut down.")
        verb: qsTr("Copy")
        first: newName
        ready: form.ready
        onAccepted: view.vms.makeCopy()
        Row {
            width: parent.width
            spacing: 12
            FormField {
                width: parent.width - 112
                label: qsTr("Name")
                problem: copying.form.nameProblem
                hint: copying.form.made
                UField {
                    id: newName
                    objectName: "copyName"
                    width: parent.width
                    text: copying.form.name
                    wrong: copying.form.nameProblem !== ""
                    Accessible.name: qsTr("Name")
                    onTextEdited: copying.form.name = text
                    onAccepted: {
                        if (copying.ready) {
                            copying.accept();
                        }
                    }
                }
            }
            FormField {
                width: 100
                label: qsTr("How many")
                USelect {
                    objectName: "copyCount"
                    width: parent.width
                    model: [1, 2, 3, 4, 5, 6, 7, 8]
                    currentIndex: copying.form.count - 1
                    Accessible.name: qsTr("How many")
                    onActivated: index => copying.form.count = index + 1
                }
            }
        }
        FormField {
            width: parent.width
            label: qsTr("Network")
            USelect {
                objectName: "copyNetwork"
                width: parent.width
                model: copying.form.networks
                currentIndex: copying.form.networks.indexOf(copying.form.network)
                displayText: currentIndex < 0 ? qsTr("Choose") : currentText
                Accessible.name: qsTr("Network")
                onActivated: index => copying.form.network = copying.form.networks[index]
            }
        }
        UCheck {
            objectName: "copyStart"
            text: qsTr("Start afterwards")
            on: copying.form.start
            onClicked: copying.form.start = !on
        }
    }
    USheet {
        id: page
        objectName: "pageSheet"
        title: qsTr("Open %1 in Proxmox?").arg(view.vms.one)
        words: view.vms.pageHost
        verb: qsTr("Open")
        onAccepted: view.vms.openPage()
    }
    USheet {
        id: adopting
        objectName: "adoptSheet"
        readonly property string problem: visible ? view.vms.labelProblem(nameHere.text) : ""
        title: qsTr("Take over a virtual machine")
        verb: qsTr("Take over")
        first: offer
        ready: offer.currentIndex >= 0 && problem === ""
        onAboutToShow: {
            offer.currentIndex = -1;
            nameHere.text = "";
        }
        onAccepted: view.vms.adopt(offer.currentText, nameHere.text)
        FormField {
            width: parent.width
            label: qsTr("Virtual machine")
            USelect {
                id: offer
                objectName: "adoptOffer"
                width: parent.width
                model: view.vms.offers
                displayText: currentIndex < 0 ? qsTr("Choose") : currentText
                Accessible.name: qsTr("Virtual machine")
                onActivated: index => nameHere.text = view.vms.labelFor(view.vms.offers[index])
            }
        }
        FormField {
            width: parent.width
            label: qsTr("Name here")
            problem: offer.currentIndex >= 0 ? adopting.problem : ""
            UField {
                id: nameHere
                objectName: "adoptLabel"
                width: parent.width
                wrong: offer.currentIndex >= 0 && adopting.problem !== ""
                Accessible.name: qsTr("Name here")
                onAccepted: {
                    if (adopting.ready) {
                        adopting.accept();
                    }
                }
            }
        }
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
        FormField {
            width: parent.width
            label: qsTr("Name")
            problem: take.problem
            UField {
                id: called
                objectName: "snapshotName"
                width: parent.width
                wrong: take.problem !== ""
                Accessible.name: qsTr("Name")
                onAccepted: {
                    if (take.ready) {
                        take.accept();
                    }
                }
            }
        }
    }
}
