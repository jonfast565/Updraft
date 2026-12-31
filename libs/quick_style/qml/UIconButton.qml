import QtQuick
import QtQuick.Templates as T

// A button that is only an icon: `text` is its name, shown on hover and read out.
T.Button {
    id: control
    property int glyph: UIcon.None
    property string why
    implicitWidth: Theme.control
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
    Accessible.name: text
    Accessible.description: enabled ? "" : why
    contentItem: Item {
        UIcon {
            anchors.centerIn: parent
            name: control.glyph
            color: control.enabled ? Theme.ink : Theme.muted
        }
    }
    background: Rectangle {
        color: control.enabled && (control.down || control.hovered) ? Theme.hover : "transparent"
        UFocus {
            shown: control.visualFocus
        }
    }
    property bool used: false   // pressed since the pointer came: its name would lie over the menu it opens
    onPressed: used = true
    HoverHandler {
        id: over
        onHoveredChanged: {
            if (!hovered) {
                control.used = false;
            }
        }
    }
    UTip {
        shown: over.hovered && !control.used
        text: control.enabled || control.why === "" ? control.text : control.why
    }
}
