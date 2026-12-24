import QtQuick
import QtQuick.Templates as T

// kind: main (one per view), plain, quiet (no outline), danger.
T.Button {
    id: control
    property string kind: "plain"
    property int glyph: UIcon.None
    property bool menu: false      // opens one
    property string why            // while it is off: the reason, shown on hover and read out
    readonly property bool filled: kind === "main" || kind === "danger"
    readonly property color letters: !enabled ? Theme.muted : kind === "main" ? Theme.onAccent : kind === "danger" ? Theme.page : kind === "quiet" ? Theme.accent : Theme.ink

    implicitWidth: Math.max(implicitHeight, row.implicitWidth + leftPadding + rightPadding)
    implicitHeight: Theme.control
    leftPadding: kind === "quiet" ? 7 : 11
    rightPadding: leftPadding
    font.pixelSize: Theme.body
    font.weight: filled ? Font.DemiBold : Font.Medium
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }   // Qt Quick presses only on Space
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
    Accessible.name: text
    Accessible.description: enabled ? "" : why

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6
            UIcon {
                visible: control.glyph !== UIcon.None
                name: control.glyph
                color: control.letters
                width: 16; height: 16
                anchors.verticalCenter: parent.verticalCenter
            }
            UText {
                visible: control.text !== ""
                text: control.text
                font: control.font
                color: control.letters
                wrapMode: Text.NoWrap
                anchors.verticalCenter: parent.verticalCenter
            }
            UIcon {
                visible: control.menu
                name: UIcon.Down
                color: control.letters
                width: 14; height: 14
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    background: Rectangle {
        radius: 7
        color: !control.enabled ? (control.kind === "quiet" ? "transparent" : Theme.tints[1])
             : control.kind === "main" ? Theme.accent : control.kind === "danger" ? Theme.tones[5]
             : control.down || control.hovered ? Theme.hover : "transparent"
        border.width: control.kind === "plain" && control.enabled ? 1 : 0
        border.color: Theme.edge
        Rectangle {   // pressed and hovered, over a filled button
            anchors.fill: parent
            radius: parent.radius
            color: Theme.dark ? "white" : "black"
            opacity: !control.filled || !control.enabled ? 0 : control.down ? 0.2 : control.hovered ? 0.1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        }
        UFocus { shown: control.visualFocus }
    }
    UTip { shown: !control.enabled && control.why !== "" && reason.hovered; text: control.why }
    HoverHandler { id: reason }
}
