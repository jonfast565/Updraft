import QtQuick
import Updraft.Style

// One open alert, with what can be done about it at its end.
UListRow {
    id: row
    required property AlertsDesk desk
    required text
    required line
    required tone
    required property string machine
    required property bool fresh
    objectName: "alert-" + key
    lead: UIcon {
        width: 16
        height: 16
        name: row.fresh ? UIcon.Alert : UIcon.Check
        color: Theme.tones[row.tone]
    }
    tail: Row {
        spacing: 0
        UButton {
            objectName: "acknowledge-" + row.key
            visible: row.fresh
            kind: "quiet"
            text: qsTr("Acknowledge")
            Accessible.name: qsTr("Acknowledge. %1").arg(row.text)
            enabled: row.desk.whyNot === ""
            why: row.desk.whyNot
            onClicked: row.desk.acknowledge(row.key)
        }
        UButton {
            objectName: "silence-" + row.key
            visible: row.machine !== ""   // the server is silenced by nobody
            kind: "quiet"
            text: qsTr("Silence…")
            Accessible.name: qsTr("Silence… %1").arg(row.text)
            enabled: row.desk.whyNot === ""
            why: row.desk.whyNot
            onClicked: row.desk.askToSilence(row.key)
        }
    }
}
