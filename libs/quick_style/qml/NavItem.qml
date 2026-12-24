import QtQuick
import QtQuick.Templates as T

// A place in the sidebar. Narrow: only its icon.
T.AbstractButton {
    id: item
    property int glyph: UIcon.None
    property int count: 0
    property bool narrow: false
    implicitHeight: Theme.control
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }   // Qt Quick presses only on Space
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
    Accessible.role: Accessible.PageTab
    Accessible.name: count > 0 ? qsTr("%1, %2").arg(text).arg(count) : text
    Accessible.selected: checked
    contentItem: Item {
        UIcon { x: item.narrow ? (parent.width - width) / 2 : 8; anchors.verticalCenter: parent.verticalCenter; name: item.glyph; color: item.checked ? Theme.accent : Theme.muted }
        UText {
            x: 34
            anchors.verticalCenter: parent.verticalCenter
            visible: !item.narrow
            text: item.text
            font.weight: item.checked ? Font.DemiBold : Font.Medium
        }
        Rectangle {
            visible: item.count > 0
            x: parent.width - width - (item.narrow ? 0 : 8)
            y: item.narrow ? -2 : (parent.height - height) / 2
            width: Math.max(16, number.implicitWidth + 8); height: 16; radius: 8
            color: Theme.accent
            UText { id: number; anchors.centerIn: parent; text: item.count; font.pixelSize: Theme.small; font.weight: Font.DemiBold; color: Theme.onAccent }
        }
    }
    background: Rectangle {
        radius: 7
        color: item.checked ? Theme.selected : item.hovered ? Theme.hover : "transparent"
        UFocus { shown: item.visualFocus }
    }
    UTip { aside: true; shown: item.narrow && item.hovered; text: item.text }
}
