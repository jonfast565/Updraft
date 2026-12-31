import QtQuick

// Text that can be selected and copied, such as an error. Plain, like UText.
TextEdit {
    textFormat: TextEdit.PlainText
    renderType: TextEdit.NativeRendering
    readOnly: true
    selectByMouse: true
    selectByKeyboard: true
    activeFocusOnTab: true
    color: Theme.ink
    selectionColor: Theme.accent
    selectedTextColor: Theme.onAccent
    font.pixelSize: Theme.body
    wrapMode: TextEdit.Wrap
    Accessible.role: Accessible.StaticText
    Accessible.name: text

    UFocus {
        anchors.margins: -4
    }
}
