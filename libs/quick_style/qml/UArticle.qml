import QtQuick

// An article of our own help: Markdown with pictures that are compiled in (ArticleText). It can be selected and copied.
TextEdit {
    id: article
    property string markdown
    signal followed(string link)
    textFormat: TextEdit.RichText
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
    text: ArticleText.html(markdown, Theme.accent, width)
    onLinkActivated: link => followed(link)
    Accessible.role: Accessible.StaticText
    Accessible.name: getText(0, length)

    HoverHandler {
        cursorShape: article.hoveredLink ? Qt.PointingHandCursor : Qt.IBeamCursor
    }
    UFocus {
        anchors.margins: -4
    }
}
