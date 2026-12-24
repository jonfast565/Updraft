import QtQuick
import QtQuick.Templates as T

T.Switch {
    id: control
    property string hint
    implicitWidth: 300
    implicitHeight: Math.max(28, words.implicitHeight)
    focusPolicy: Qt.StrongFocus
    Accessible.name: text
    Accessible.description: hint
    indicator: Rectangle {
        x: control.width - width
        y: 2
        width: 38; height: 22; radius: 11
        color: control.checked ? (control.enabled ? Theme.accent : Theme.muted) : "transparent"
        border.width: control.checked ? 0 : 1.5
        border.color: Theme.edge
        Rectangle {
            x: control.checked ? parent.width - width - 4 : 4
            anchors.verticalCenter: parent.verticalCenter
            width: 14; height: 14; radius: 7
            color: control.checked ? Theme.onAccent : Theme.edge
            Behavior on x { NumberAnimation { duration: Theme.quick } }
        }
        UFocus { radius: 14; shown: control.visualFocus }
    }
    contentItem: Column {
        id: words
        rightPadding: 56
        UText { width: parent.width - 56; text: control.text; font.weight: Font.Medium; color: control.enabled ? Theme.ink : Theme.muted }
        UText { width: parent.width - 56; visible: control.hint !== ""; text: control.hint; font.pixelSize: Theme.small; color: Theme.muted }
    }
}
