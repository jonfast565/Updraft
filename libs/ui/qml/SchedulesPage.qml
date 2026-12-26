pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Which scripts run here by themselves, and when next.
Item {
    id: view
    required property AgentDesk desk
    Binding { target: view.desk.scripts; property: "shown"; value: view.visible }
    UText { id: head; x: Theme.pad; height: Theme.header; verticalAlignment: Text.AlignVCenter; text: qsTr("Scheduled scripts"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
    Flickable {
        anchors { top: head.bottom; bottom: parent.bottom; left: parent.left; right: parent.right }
        contentHeight: all.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: parent.width
            Repeater {
                model: view.desk.scripts.rows
                UFact { required name; required property string next; objectName: "scheduled"; width: all.width; value: next }
            }
        }
    }
    UEmpty {
        objectName: "noSchedules"
        anchors.fill: parent
        visible: view.desk.scripts.rows.count === 0
        glyph: UIcon.Clock
        title: view.desk.online ? qsTr("No script is scheduled") : view.desk.offTitle
        text: view.desk.online ? "" : view.desk.offText
    }
}
