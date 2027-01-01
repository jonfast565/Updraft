import QtQuick
import Updraft.Style

// Whoever types elsewhere when this comes up must not say yes by it: Return and Escape always mean Deny, and Deny has the
// keyboard.
UNotice {
    id: view
    required property DeskConsent notice
    title: notice.title
    glyph: notice.microphone ? UIcon.Microphone : UIcon.Computer
    headline: notice.question
    points: notice.points
    foot: notice.countdown
    onClosing: notice.deny()
    Shortcut {
        sequences: ["Escape", "Return", "Enter"]
        onActivated: view.notice.deny()
    }
    UButton {
        objectName: "deny"
        kind: "main"
        text: qsTr("Deny")
        focus: true
        onClicked: view.notice.deny()
    }
    UButton {
        objectName: "allowSeeing"
        visible: view.notice.mayNarrow
        text: qsTr("Only see")
        onClicked: view.notice.allowSeeing()
    }
    UButton {
        objectName: "allow"
        text: qsTr("Allow")
        onClicked: view.notice.allow()
    }
}
