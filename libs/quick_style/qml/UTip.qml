import QtQuick
import QtQuick.Templates as T

// A few words beside what the pointer is on.
T.ToolTip {
    id: tip
    property bool shown: false
    property bool aside: false   // to the right, where something is below
    visible: shown
    delay: 400
    popupType: T.Popup.Item
    margins: 6
    padding: 8
    x: aside && parent ? parent.width + 8 : 0
    y: !parent ? 0 : aside ? (parent.height - height) / 2 : parent.height + 6
    implicitWidth: Math.min(280, words.implicitWidth + 2 * padding)
    implicitHeight: words.implicitHeight + 2 * padding
    contentItem: UText {
        id: words
        objectName: "tip"
        text: tip.text
        font.pixelSize: Theme.small
        color: Theme.page
    }
    background: Rectangle {
        color: Theme.ink
    }
}
