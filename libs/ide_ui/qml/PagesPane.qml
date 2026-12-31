pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// A page of the wizard as it will look, with the properties of the page and of the field picked on it.
FocusScope {
    id: pane
    required property IdeDesk desk
    readonly property PagesDesk pages: desk.pages
    readonly property bool some: pages.page >= 0
    function begin(): void {
        if (some) {
            canvas.forceActiveFocus();
        }
    }
    UEmpty {
        anchors.fill: parent
        visible: !pane.some
        glyph: UIcon.Window
        title: qsTr("No custom pages yet")
        text: qsTr("A custom page asks the person installing for something. The answers are variables of the script.")
        action: qsTr("Add page")
        onTriggered: pane.desk.addPage()
    }
    Rectangle {
        visible: pane.some
        anchors {
            left: parent.left
            right: side.left
            top: parent.top
            bottom: parent.bottom
        }
        color: Theme.ground
        PageCanvas {
            id: canvas
            objectName: "canvas"
            anchors.fill: parent
            focus: true
            pages: pane.pages
            onPropertiesWanted: form.begin()
        }
    }
    Rectangle {
        id: side
        visible: pane.some
        anchors {
            right: parent.right
            top: parent.top
            bottom: parent.bottom
        }
        width: edge.size
        color: Theme.page
        Rectangle {
            z: 1
            width: 1
            height: parent.height
            color: Theme.line
        }
        FormScroll {
            anchors.fill: parent
            PropertyForm {
                id: form
                width: parent.width
                pages: pane.pages
                onCanvasWanted: canvas.forceActiveFocus()
            }
        }
    }
    UGrip {
        id: edge
        objectName: "propertiesEdge"
        visible: pane.some
        after: true
        keptAs: "page-properties"
        about: qsTr("Width of the properties")
        at: side.x
        standard: Math.max(260, Math.min(340, parent.width * 0.38))
        least: 220
        most: Math.max(standard, parent.width - 260)
    }
}
