import QtQuick
import Updraft.Style

// The name of a list, and what can be done with all of it.
Item {
    property alias text: heading.text
    default property alias tools: ends.data
    implicitHeight: Theme.header
    UText { id: heading; x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
    Row { id: ends; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } }
}
