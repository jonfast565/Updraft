pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// How many machines it reaches, and those known not to do it.
Column {
    id: reach
    required property SendDesk desk
    spacing: 2
    UText {
        objectName: "reach"
        width: parent.width
        visible: text !== ""
        text: reach.desk.reach
        font.weight: Font.Medium
    }
    Repeater {
        model: reach.desk.refusals.slice(0, 4)
        UText {
            required property var modelData
            width: reach.width
            text: qsTr("%1: %2").arg(modelData.machine).arg(modelData.why)
            color: Theme.muted
            font.pixelSize: Theme.small
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
        }
    }
    UText {
        visible: reach.desk.refusals.length > 4
        text: qsTr("and %1 more").arg(reach.desk.refusals.length - 4)
        color: Theme.muted
        font.pixelSize: Theme.small
    }
}
