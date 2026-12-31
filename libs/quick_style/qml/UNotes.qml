import QtQuick

// Release notes: Markdown without HTML or pictures (ReleaseNotes).
Text {
    id: notes
    property string markdown
    objectName: "notes"
    textFormat: Text.RichText
    renderType: Text.NativeRendering
    color: Theme.ink
    font.pixelSize: Theme.body
    lineHeight: 1.15
    wrapMode: Text.Wrap
    text: ReleaseNotes.html(markdown, Theme.accent)
    onLinkActivated: link => ReleaseNotes.open(link)
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("What's new")

    HoverHandler {
        cursorShape: notes.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
}
