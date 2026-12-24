import QtQuick

// Every text of our windows. Plain: names, errors and output come from elsewhere and are never markup.
Text {
    textFormat: Text.PlainText
    renderType: Text.NativeRendering
    color: Theme.ink
    font.pixelSize: Theme.body
    wrapMode: Text.Wrap
}
