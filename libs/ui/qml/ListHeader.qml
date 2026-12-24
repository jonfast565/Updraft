import QtQuick
import Updraft.Style

// The name of a list, and what can be done with all of it.
Item {
    property alias text: heading.text
    default property alias tools: right.data
    implicitHeight: 60
    UText { id: heading; x: 18; anchors.verticalCenter: parent.verticalCenter; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
    Row { id: right; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } }
}
