import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The steps of the install, for who asks.
Column {
    id: box
    required property ProductPage page
    property bool open: false
    visible: page.product && page.log !== ""
    spacing: 4
    Row {
        x: -8
        UButton {
            objectName: "steps"
            kind: "quiet"
            glyph: UIcon.Details
            text: box.open ? qsTr("Hide steps") : qsTr("Show steps")
            onClicked: box.open = !box.open
        }
        UButton {
            kind: "quiet"
            visible: box.open
            glyph: UIcon.Copy
            text: qsTr("Copy")
            onClicked: {
                log.selectAll();
                log.copy();
                log.deselect();
            }
        }
    }
    Rectangle {
        visible: box.open
        width: parent.width
        height: 170
        color: Theme.page
        border.width: 1
        border.color: Theme.line
        Flickable {
            id: flick
            anchors {
                fill: parent
                margins: 8
            }
            clip: true
            contentHeight: log.height
            contentY: Math.max(0, contentHeight - height)
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: UScroll {}
            USelectable {
                id: log
                objectName: "log"
                width: flick.width - 12
                text: box.page.log
                font.family: Theme.mono
                font.pixelSize: Theme.small
                color: Theme.muted
                Accessible.name: qsTr("Steps of the install")
            }
        }
    }
}
