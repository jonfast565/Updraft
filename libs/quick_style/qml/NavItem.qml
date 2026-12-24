import QtQuick
import QtQuick.Templates as T

// A place in the sidebar. Narrow: only its icon.
T.AbstractButton {
    id: item
    property int glyph: UIcon.None
    property int count: 0
    property bool narrow: false
    implicitHeight: 36
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.PageTab
    Accessible.name: count > 0 ? qsTr("%1, %2").arg(text).arg(count) : text
    Accessible.selected: checked
    contentItem: Item {
        UIcon { x: item.narrow ? (parent.width - width) / 2 : 10; anchors.verticalCenter: parent.verticalCenter; name: item.glyph; color: item.checked ? Theme.accent : Theme.muted }
        UText {
            x: 38
            anchors.verticalCenter: parent.verticalCenter
            visible: !item.narrow
            text: item.text
            font.weight: item.checked ? Font.DemiBold : Font.Medium
        }
        Rectangle {
            visible: item.count > 0
            anchors { right: parent.right; rightMargin: item.narrow ? 2 : 8; top: item.narrow ? parent.top : undefined; verticalCenter: item.narrow ? undefined : parent.verticalCenter }
            width: Math.max(18, number.implicitWidth + 10); height: 18; radius: 9
            color: Theme.accent
            UText { id: number; anchors.centerIn: parent; text: item.count; font.pixelSize: Theme.small; font.weight: Font.DemiBold; color: Theme.onAccent }
        }
    }
    background: Rectangle {
        radius: 9
        color: item.checked ? Theme.selected : item.hovered ? Theme.hover : "transparent"
        UFocus { shown: item.visualFocus }
    }
    UTip { aside: true; shown: item.narrow && item.hovered; text: item.text }
}
