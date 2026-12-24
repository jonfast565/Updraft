pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

T.ComboBox {
    id: box
    implicitWidth: 240
    implicitHeight: 34
    leftPadding: 10
    rightPadding: 34
    font.pixelSize: Theme.body
    focusPolicy: Qt.StrongFocus
    contentItem: UText { text: box.displayText; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight; wrapMode: Text.NoWrap }
    indicator: UIcon { x: box.width - 26; y: 9; width: 16; height: 16; name: UIcon.Down; color: Theme.muted }
    background: Rectangle {
        radius: 8
        color: Theme.page
        border.width: box.activeFocus || box.popup.visible ? 2 : 1
        border.color: box.activeFocus || box.popup.visible ? Theme.accent : Theme.edge
    }
    delegate: T.ItemDelegate {
        id: choice
        required property int index
        required property var modelData
        width: ListView.view.width
        implicitHeight: 30
        text: modelData
        highlighted: box.highlightedIndex === index
        Accessible.name: text
        contentItem: UText { leftPadding: 10; text: choice.text; verticalAlignment: Text.AlignVCenter; wrapMode: Text.NoWrap; elide: Text.ElideRight; font.weight: box.currentIndex === choice.index ? Font.DemiBold : Font.Normal }
        background: Rectangle { radius: 7; color: choice.highlighted ? Theme.selected : "transparent" }
    }
    popup: T.Popup {
        y: box.height + 4
        width: box.width
        implicitHeight: Math.min(260, contentItem.implicitHeight + 12)
        padding: 6
        margins: 8
        popupType: T.Popup.Item
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: box.popup.visible ? box.delegateModel : null
            currentIndex: box.highlightedIndex
            T.ScrollBar.vertical: UScroll {}
        }
        background: Rectangle { radius: 10; color: Theme.raised; border.width: 1; border.color: Theme.edge }
    }
}
