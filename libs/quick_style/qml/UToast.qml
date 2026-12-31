import QtQuick

// A message that floats in the top right corner of its window, over the names there and above the rows of buttons, and moves nothing.
// Good news goes after a while, but not while the pointer is on it. A problem stays until somebody puts it away.
UBanner {
    id: toast
    property int lasts: 10000      // milliseconds
    z: 50
    anchors {
        top: parent?.top
        right: parent?.right
        margins: 8
    }
    width: Math.min(410, (parent?.width ?? 0) - 16)
    air: 7
    opacity: visible ? 1 : 0
    Behavior on opacity {
        NumberAnimation {
            duration: Theme.calm
        }
    }
    HoverHandler {
        id: over
    }
    onTextChanged: {
        if (gone.running) {
            gone.restart();
        }
    }
    Timer {
        id: gone
        interval: toast.lasts
        running: toast.visible && toast.tone === 3 && !over.hovered
        onTriggered: toast.dismissed()
    }
    // What is under it gets neither its clicks nor its scrolling.
    MouseArea {
        z: -1
        anchors.fill: parent
        hoverEnabled: true
        onWheel: wheel => wheel.accepted = true
    }
}
