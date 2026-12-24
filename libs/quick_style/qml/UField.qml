import QtQuick
import QtQuick.Templates as T

T.TextField {
    id: field
    property bool wrong: false
    implicitWidth: 240
    implicitHeight: Theme.control
    leftPadding: 8
    rightPadding: 8
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Theme.body
    color: Theme.ink
    placeholderTextColor: Theme.muted
    selectionColor: Theme.accent
    selectedTextColor: Theme.onAccent
    selectByMouse: true
    background: Rectangle {
        radius: 7
        color: Theme.page
        border.width: field.activeFocus ? 2 : 1
        border.color: field.wrong ? Theme.tones[5] : field.activeFocus ? Theme.accent : Theme.edge
    }
}
