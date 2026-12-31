import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// The other machine's screen, whole or at its own size.
Flickable {
    id: pad
    required property DeskPane pane
    property alias item: view
    contentWidth: view.width
    contentHeight: view.height
    interactive: !pane.fit && !pane.control   // a drag is the other machine's
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    T.ScrollBar.vertical: UScroll {}
    T.ScrollBar.horizontal: UScroll {}
    DeskItem {
        id: view
        objectName: "desk"
        pane: pad.pane
        width: pad.pane.fit ? pad.width : Math.max(pad.width, actual.width)
        height: pad.pane.fit ? pad.height : Math.max(pad.height, actual.height)
        ring: "#8db4ff"
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("The other machine's screen")
    }
}
