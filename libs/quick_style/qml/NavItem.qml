import QtQuick
import QtQuick.Templates as T

// A place in the sidebar. Narrow: only its icon.
T.AbstractButton {
    id: item
    property int glyph: UIcon.None
    property int count: 0
    property bool narrow: false
    property string why            // while it is off
    implicitHeight: Theme.control
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Keys.onReturnPressed: event => {
        if (!event.isAutoRepeat) {
            click();
        }
    }   // Qt Quick presses only on Space
    Keys.onEnterPressed: event => {
        if (!event.isAutoRepeat) {
            click();
        }
    }
    Accessible.role: Accessible.PageTab
    Accessible.name: count > 0 ? qsTr("%1, %2").arg(text).arg(count) : text
    Accessible.selected: checked
    Accessible.description: enabled ? "" : why
    Accessible.onPressAction: {
        if (enabled) {
            click();
        }
    }   // Qt presses buttons for a screen reader, but not what has this role
    contentItem: Item {
        UIcon {
            x: item.narrow ? (parent.width - width) / 2 : 14
            anchors.verticalCenter: parent.verticalCenter
            name: item.glyph
            color: item.checked ? Theme.accent : Theme.muted
        }
        UText {
            x: 40
            anchors.verticalCenter: parent.verticalCenter
            visible: !item.narrow
            width: Math.min(implicitWidth, parent.width - x - (item.count > 0 ? 34 : 8))
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
            text: item.text
            color: item.enabled ? Theme.ink : Theme.muted
            font.weight: item.checked ? Font.DemiBold : Font.Medium
        }
        Rectangle {
            visible: item.count > 0
            x: parent.width - width - (item.narrow ? 2 : 12)
            y: item.narrow ? 0 : (parent.height - height) / 2
            width: item.narrow ? 6 : Math.max(16, number.implicitWidth + 8)
            height: item.narrow ? 6 : 16
            color: Theme.accent
            UText {
                id: number
                visible: !item.narrow
                anchors.centerIn: parent
                text: item.count
                font.pixelSize: Theme.small
                font.weight: Font.DemiBold
                color: Theme.onAccent
            }
        }
    }
    background: Rectangle {
        color: item.checked ? Theme.selected : item.hovered ? Theme.hover : "transparent"
        Rectangle {
            visible: item.checked
            width: 2
            height: parent.height
            color: Theme.accent
        }
        UFocus {
            anchors.margins: 0
            shown: item.visualFocus
        }
    }
    HoverHandler {
        id: over
    }
    UTip {
        aside: true
        shown: over.hovered && (item.narrow || (!item.enabled && item.why !== ""))
        text: item.enabled || item.why === "" ? item.text : item.why
    }
}
