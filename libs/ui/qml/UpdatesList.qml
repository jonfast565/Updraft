pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

Item {
    id: view
    required property AgentDesk desk
    function find(): void {
        header.find();
    }
    ListHeader {
        id: header
        width: parent.width
        name: qsTr("Search updates")
        fieldName: "updatesSearch"
        search: view.desk.updates.search
        onSought: text => view.desk.updates.search = text
        onDown: rows.forceActiveFocus(Qt.TabFocusReason)
        UButton {
            objectName: "check"
            kind: "quiet"
            text: view.desk.checking ? qsTr("Checking") : qsTr("Check")
            Accessible.name: qsTr("Check for updates")
            glyph: UIcon.Refresh
            enabled: view.desk.canCheck
            why: view.desk.checking ? qsTr("It is checking now.") : view.desk.off
            onClicked: view.desk.check()
        }
    }
    UList {
        id: rows
        objectName: "products"
        anchors {
            left: parent.left
            right: parent.right
            top: header.bottom
            bottom: parent.bottom
        }
        name: qsTr("Updates")
        model: view.desk.updates
        chosen: view.desk.updates.current
        onPicked: key => view.desk.updates.current = key
        section.property: "group"
        section.delegate: GroupHeading {
            required property string section
            text: section
        }
        delegate: UListRow {
            id: row
            required property string name
            required property string version
            required property int hue
            required property int glyph
            required progress
            required line
            required tone
            text: name
            end: version
            selected: key === view.desk.updates.current
            lead: UTile {
                name: row.name
                hue: row.hue
                glyph: row.glyph
            }
        }
    }
    Column {
        objectName: "noUpdateFound"
        anchors.centerIn: parent
        visible: view.desk.updates.count === 0 && view.desk.updates.anything
        spacing: 8
        UText {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Nothing matches")
            color: Theme.muted
        }
        UButton {
            objectName: "allUpdates"
            anchors.horizontalCenter: parent.horizontalCenter
            kind: "quiet"
            text: qsTr("Show all")
            onClicked: view.desk.updates.search = ""
        }
    }
    UText {
        anchors.centerIn: parent
        visible: !view.desk.updates.anything && view.desk.online
        text: view.desk.loading ? qsTr("Loading") : qsTr("No products")
        color: Theme.muted
    }
}
