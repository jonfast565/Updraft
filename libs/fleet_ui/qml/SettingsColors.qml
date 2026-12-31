pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The colours in use. They are changed in a sheet of their own, which the menu opens as well.
Column {
    id: page
    required property var colors
    signal asked
    Repeater {
        model: page.colors
        Item {
            id: one
            required property var modelData
            width: page.width
            height: fact.height
            UFact {
                id: fact
                width: parent.width - 34
                name: one.modelData.name
                value: one.modelData.value
            }
            Rectangle {
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                width: 16
                height: 16
                color: one.modelData.color
                border {
                    width: 1
                    color: Theme.edge
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 12
        spacing: 8
        UButton {
            objectName: "colorsOpen"
            text: qsTr("Colors…")
            onClicked: page.asked()
        }
        UText {
            width: parent.width
            text: qsTr("All Updraft apps on this computer share these.")
            color: Theme.muted
            font.pixelSize: Theme.small
        }
    }
}
