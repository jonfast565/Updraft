import QtQuick

// The name over a list or a page, with what belongs to it at its right end. It has a line under it where rows or text begin at once; a
// search field or tabs belong to it still, and tabs bring a line of their own.
Item {
    id: header
    default property alias tools: ends.data
    property alias beside: after.data    // right behind the name: an info button
    property alias text: called.text
    property alias calledAs: called.objectName
    property bool lined: false
    property real edge: Theme.pad        // of the tools; less for a button without a frame, so that its letters stand in line
    width: parent?.width ?? 0
    implicitHeight: Theme.header
    UText {
        id: called
        x: Theme.pad
        width: Math.min(implicitWidth, Math.max(0, header.width - x - after.width - ends.width - header.edge - 8))
        anchors.verticalCenter: parent.verticalCenter
        font.pixelSize: Theme.title
        font.weight: Font.Bold
        wrapMode: Text.NoWrap
        elide: Text.ElideRight
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    Row {
        id: after
        anchors {
            left: called.right
            leftMargin: 4
            verticalCenter: parent.verticalCenter
        }
    }
    Row {
        id: ends
        anchors {
            right: parent.right
            rightMargin: header.edge
            verticalCenter: parent.verticalCenter
        }
        spacing: 4
    }
    Rectangle {
        visible: header.lined
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
