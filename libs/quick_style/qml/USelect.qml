pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

T.ComboBox {
    id: box
    property var whys: [] // beside each choice: why it can't be taken, "" when it can
    implicitWidth: 240
    implicitHeight: Theme.control
    leftPadding: 8
    rightPadding: 28
    font.pixelSize: Theme.body
    focusPolicy: Qt.StrongFocus
    contentItem: UText {
        text: box.displayText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
    }
    indicator: UIcon {
        x: box.width - 22
        y: (box.height - height) / 2
        width: 16
        height: 16
        name: UIcon.Down
        color: Theme.muted
    }
    background: Rectangle {
        color: Theme.page
        border.width: box.activeFocus || box.popup.visible ? 2 : 1
        border.color: box.activeFocus || box.popup.visible ? Theme.accent : Theme.edge
    }
    delegate: T.ItemDelegate {
        id: choice
        required property int index
        required property var modelData
        readonly property string why: box.whys[index] ?? ""
        width: ListView.view.width
        implicitHeight: 26
        text: why === "" ? modelData : modelData + " · " + why
        enabled: why === ""
        highlighted: box.highlightedIndex === index
        Accessible.name: text
        contentItem: UText {
            leftPadding: 6
            text: choice.text
            color: choice.enabled ? Theme.ink : Theme.muted
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
            font.weight: box.currentIndex === choice.index ? Font.DemiBold : Font.Normal
        }
        background: Rectangle {
            color: choice.highlighted ? Theme.selected : "transparent"
        }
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
        background: Rectangle {
            color: Theme.raised
            border.width: 1
            border.color: Theme.edge
        }
    }
}
