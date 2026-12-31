import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// Operations on a host's virtual machines, and for the chosen one the fields it takes.
Row {
    id: fields
    required property VmListForm form
    property real scrolled
    property real room: 400
    readonly property bool creates: form.values["hypervisor"] !== undefined
    spacing: 16
    RecordList {
        id: side
        width: 200
        scrolled: fields.scrolled
        room: fields.room
        form: fields.form
    }
    Column {
        id: one
        readonly property real half: (width - 12) / 2
        readonly property real third: (width - 24) / 3
        visible: fields.form.record !== ""
        width: parent.width - side.width - 16
        spacing: 8
        Row {
            width: parent.width
            spacing: 12
            RecordSelect {
                width: one.half
                form: fields.form
                of: "op"
            }
            RecordField {
                width: one.half
                form: fields.form
                of: "name"
                holder: "lab01"
            }
        }
        RecordField {
            width: one.half
            form: fields.form
            of: "snapshot"
            holder: "before-2-1-0"
        }
        Row {
            visible: fields.creates
            width: parent.width
            spacing: 12
            RecordSelect {
                width: one.half
                form: fields.form
                of: "hypervisor"
            }
            RecordSelect {
                width: one.half
                form: fields.form
                of: "from"
            }
        }
        RecordField {
            width: parent.width
            form: fields.form
            of: "template"
            holder: qsTr("As the host's owner named it")
        }
        RecordField {
            width: parent.width
            form: fields.form
            of: "image"
            holder: qsTr("As the host's owner named it")
        }
        RecordField {
            width: parent.width
            form: fields.form
            of: "from_vm"
            holder: qsTr("As its hypervisor shows it")
        }
        RecordField {
            width: parent.width
            form: fields.form
            of: "copy_of"
            holder: "lab01"
        }
        Row {
            visible: fields.form.values["spec.arch"] !== undefined
            width: parent.width
            spacing: 12
            RecordSelect {
                width: one.half
                form: fields.form
                of: "spec.guest"
            }
            RecordSelect {
                width: one.half
                form: fields.form
                of: "spec.arch"
            }
        }
        Row {
            visible: fields.form.values["spec.arch"] !== undefined
            width: parent.width
            spacing: 12
            RecordField {
                width: one.third
                form: fields.form
                of: "spec.cpus"
            }
            RecordField {
                width: one.third
                form: fields.form
                of: "spec.memory_mib"
            }
            RecordField {
                width: one.third
                form: fields.form
                of: "spec.disk_gib"
            }
        }
        Row {
            visible: fields.creates
            width: parent.width
            spacing: 12
            RecordField {
                width: one.half
                form: fields.form
                of: "network"
                holder: qsTr("As the host's owner named it")
            }
            RecordField {
                width: one.half
                form: fields.form
                of: "mac"
                holder: fields.form.values["hypervisor"] === "fusion" ? "00:50:56:00:12:34" : "52:54:00:12:34:56"
            }
        }
        Row {
            visible: fields.creates
            width: parent.width
            spacing: 12
            RecordSelect {
                width: one.half
                form: fields.form
                of: "boot"
            }
            UCheck {
                objectName: "start"
                y: parent.height - height
                width: one.half
                text: fields.form.labels["start"]
                on: fields.form.values["start"] ?? false
                onClicked: fields.form.set("start", !on)
            }
        }
        Item {
            objectName: "loss"
            visible: fields.form.loss !== ""
            width: parent.width
            height: told.height
            UIcon {
                width: 16
                height: 16
                y: 1
                name: UIcon.Alert
                color: Theme.tones[5]
            }
            UText {
                id: told
                x: 24
                width: parent.width - x
                text: fields.form.loss
            }
        }
    }
}
