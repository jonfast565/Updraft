import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

Column {
    id: fields
    required property CollectForm form
    spacing: 8
    PickList {
        objectName: "fileLists"
        width: parent.width
        label: qsTr("File lists")
        placeholder: qsTr("Another list")
        model: fields.form.lists
    }
    PickList {
        objectName: "vmPictures"
        width: parent.width
        label: qsTr("Pictures of VMs")
        placeholder: qsTr("Another VM")
        model: fields.form.vms
    }
}
