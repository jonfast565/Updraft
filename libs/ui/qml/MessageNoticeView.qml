import QtQuick
import Updraft.Style

UNotice {
    id: view
    required property MessageNotice notice
    title: qsTr("Message")
    glyph: notice.urgent ? UIcon.Alert : UIcon.Info
    tone: notice.urgent ? 4 : 2
    headline: notice.headline
    words: notice.words
    foot: notice.from
    onClosing: notice.close()
    Shortcut {
        sequences: ["Escape"]
        onActivated: view.notice.close()
    }
    UButton {
        objectName: "close"
        kind: "main"
        focus: true
        text: qsTr("Close")
        Accessible.name: qsTr("Close this message")
        onClicked: view.notice.close()
    }
}
