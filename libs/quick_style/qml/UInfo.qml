import QtQuick
import QtQuick.Templates as T

// The longer explanation, for who asks.
UIconButton {
    id: info
    property string about          // what it explains, for a screen reader
    property string words
    glyph: UIcon.Info
    text: qsTr("About %1").arg(about)
    onClicked: bubble.visible ? bubble.close() : bubble.open()
    T.Popup {
        id: bubble
        objectName: "bubble"
        y: info.height + 4
        x: info.width - width
        width: 320
        implicitHeight: contentItem.implicitHeight + 2 * padding   // the template has none, and the background would be flat
        margins: 8
        padding: 10
        popupType: T.Popup.Item
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
        contentItem: UText { text: info.words; Accessible.role: Accessible.StaticText; Accessible.name: text }
        background: Rectangle { color: Theme.raised; border.width: 1; border.color: Theme.edge }
    }
}
