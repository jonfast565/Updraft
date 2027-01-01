import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// Machines prove themselves with keys of their own. They are looked after where machines join.
Column {
    id: page
    required property KeysDesk desk
    UFact {
        objectName: "machineKeys"
        name: qsTr("Keys of machines")
        value: page.desk.machinesText
    }
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 12
        spacing: 8
        UButton {
            objectName: "openJoining"
            kind: "main"
            text: qsTr("Show joining")
            onClicked: page.desk.openMachines()
        }
    }
}
