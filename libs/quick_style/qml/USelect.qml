pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

T.ComboBox {
    id: box
    implicitWidth: 240
    implicitHeight: Theme.control
    leftPadding: 8
    rightPadding: 28
    font.pixelSize: Theme.body
    focusPolicy: Qt.StrongFocus
    contentItem: UText { text: box.displayText; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight; wrapMode: Text.NoWrap }
    indicator: UIcon { x: box.width - 22; y: (box.height - height) / 2; width: 16; height: 16; name: UIcon.Down; color: Theme.muted }
    background: Rectangle {
        radius: 7
        color: Theme.page
        border.width: box.activeFocus || box.popup.visible ? 2 : 1
        border.color: box.activeFocus || box.popup.visible ? Theme.accent : Theme.edge
    }
    delegate: T.ItemDelegate {
        id: choice
        required property int index
        required property var modelData
        width: ListView.view.width
        implicitHeight: 26
        text: modelData
        highlighted: box.highlightedIndex === index
        Accessible.name: text
        contentItem: UText { leftPadding: 6; text: choice.text; verticalAlignment: Text.AlignVCenter; wrapMode: Text.NoWrap; elide: Text.ElideRight; font.weight: box.currentIndex === choice.index ? Font.DemiBold : Font.Normal }
        background: Rectangle { radius: 5; color: choice.highlighted ? Theme.selected : "transparent" }
    }
    popup: T.Popup {
        y: box.height + 4
        width: box.width
        implicitHeight: Math.min(260, contentItem.implicitHeight + 8)
        padding: 4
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
