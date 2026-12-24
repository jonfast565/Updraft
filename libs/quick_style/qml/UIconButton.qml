import QtQuick
import QtQuick.Templates as T

// A button that is only an icon: `text` is its name, shown on hover and read out.
T.Button {
    id: control
    property int glyph: UIcon.None
    property string why
    implicitWidth: 32
    implicitHeight: 32
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }   // Qt Quick presses only on Space
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
    Accessible.name: text
    Accessible.description: enabled ? "" : why
    contentItem: Item {
        UIcon { anchors.centerIn: parent; name: control.glyph; color: control.enabled ? Theme.ink : Theme.muted }
    }
    background: Rectangle {
        radius: 8
        color: control.enabled && (control.down || control.hovered) ? Theme.hover : "transparent"
        UFocus { shown: control.visualFocus }
    }
    HoverHandler { id: over }
    UTip { shown: over.hovered && !control.down; text: control.enabled || control.why === "" ? control.text : control.why }
}
