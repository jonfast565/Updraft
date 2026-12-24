import QtQuick
import QtQuick.Templates as T

// A few words beside what the pointer is on.
T.ToolTip {
    id: tip
    property bool shown: false
    visible: shown
    delay: 400
    popupType: T.Popup.Item
    margins: 6
    padding: 8
    y: parent ? parent.height + 6 : 0
    implicitWidth: Math.min(280, words.implicitWidth + 2 * padding)
    implicitHeight: words.implicitHeight + 2 * padding
    contentItem: UText { id: words; text: tip.text; font.pixelSize: Theme.small; color: Theme.page }
    background: Rectangle { radius: 7; color: Theme.ink }
}
