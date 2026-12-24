pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

Item {
    id: view
    required property AgentDesk desk
    ListHeader {
        id: header
        width: parent.width
        text: qsTr("Updates")
        UButton {
            objectName: "check"
            kind: "quiet"
            text: view.desk.checking ? qsTr("Checking") : qsTr("Check")
            Accessible.name: qsTr("Check for updates")
            glyph: UIcon.Refresh
            enabled: view.desk.online && !view.desk.checking
            why: view.desk.online ? "" : qsTr("The updater is not running.")
            onClicked: view.desk.check()
        }
    }
    UList {
        objectName: "products"
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        name: qsTr("Updates")
        model: view.desk.updates
        chosen: view.desk.updates.current
        onPicked: key => view.desk.updates.current = key
        section.property: "group"
        section.delegate: GroupHeading { required property string section; text: section }
        delegate: UListRow {
            id: row
            required property string name
            required property string version
            required property int hue
            required property int glyph
            required property double progress
            required line
            required tone
            text: name
            end: version
            selected: key === view.desk.updates.current
            lead: UTile { name: row.name; hue: row.hue; glyph: row.glyph }
            tail: URing { visible: row.progress >= 0; value: row.progress; color: Theme.accent; track: Theme.tints[2] }
        }
    }
    UText {
        anchors.centerIn: parent
        visible: view.desk.updates.count === 0 && view.desk.online
        text: view.desk.loading ? qsTr("Loading") : qsTr("No products")
        color: Theme.muted
    }
}
