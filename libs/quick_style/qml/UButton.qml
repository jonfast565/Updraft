import QtQuick
import QtQuick.Templates as T

// kind: main (one per view), plain, quiet (no outline), danger. With a `tip` it can do without text: an icon that says on
// hover what it is.
T.Button {
    id: control
    property string kind: "plain"
    property int glyph: UIcon.None
    property bool menu: false      // opens one
    property string why            // while it is off: the reason, shown on hover and read out
    property string tip            // its name, where the text leaves it out
    property bool used: false      // pressed since the pointer came: the tip would lie over the menu it opens
    onPressed: used = true
    readonly property bool filled: kind === "main" || kind === "danger"
    readonly property color letters: !enabled ? Theme.muted : kind === "main" ? Theme.onAccent : kind === "danger" ? Theme.page : kind === "quiet" ? Theme.accent : Theme.ink

    implicitWidth: Math.max(implicitHeight, row.implicitWidth + leftPadding + rightPadding)
    implicitHeight: Theme.control
    leftPadding: text === "" ? 5 : kind === "quiet" ? 7 : tip !== "" ? 8 : 11
    rightPadding: leftPadding
    font.pixelSize: Theme.body
    font.weight: filled ? Font.DemiBold : Font.Medium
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
    Accessible.name: tip !== "" ? tip : text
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
                width: 16
                height: 16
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
                width: 14
                height: 14
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    background: Rectangle {
        color: !control.enabled ? (control.kind === "quiet" ? "transparent" : Theme.tints[1]) : control.kind === "main" ? Theme.accent : control.kind === "danger" ? Theme.tones[5] : control.down || control.hovered ? Theme.hover : "transparent"
        border.width: control.kind === "plain" && control.enabled ? 1 : 0
        border.color: Theme.edge
        Rectangle {   // pressed and hovered, over a filled button
            anchors.fill: parent
            color: Theme.dark ? "white" : "black"
            opacity: !control.filled || !control.enabled ? 0 : control.down ? 0.2 : control.hovered ? 0.1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: Theme.quick
                }
            }
        }
        UFocus {
            shown: control.visualFocus
        }
    }
    UTip {
        readonly property string off: control.enabled ? "" : control.why
        shown: reason.hovered && text !== "" && !control.used
        text: control.tip !== "" && off !== "" ? control.tip + "\n" + off : control.tip + off
    }
    HoverHandler {
        id: reason
        onHoveredChanged: {
            if (!hovered) {
                control.used = false;
            }
        }
    }
}
