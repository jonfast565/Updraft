import QtQuick
import Updraft.Style

UNotice {
    id: view
    required property Refusal refusal
    title: qsTranslate("QObject", "Setup")
    glyph: UIcon.Alert
    tone: 5
    headline: qsTranslate("QObject", "Setup can't start")
    words: refusal.why
    Shortcut {
        sequences: ["Escape"]
        onActivated: view.close()
    }
    UButton {
        objectName: "close"
        kind: "main"
        focus: true
        text: qsTranslate("QObject", "Close")
        onClicked: view.close()
    }
}
