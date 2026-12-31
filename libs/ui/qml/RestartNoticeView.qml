import QtQuick
import Updraft.Style

UNotice {
    id: view
    required property RestartNotice notice
    title: qsTr("Restart")
    glyph: UIcon.Power
    tone: 4
    headline: notice.headline
    words: notice.details
    more: qsTr("This computer's administrator decides when it may restart and how long you can postpone it. You can also restart it yourself earlier.")
    foot: notice.countdown
    onClosing: notice.close()
    Shortcut {
        sequences: ["Escape"]
        onActivated: view.notice.close()
    }
    UButton {
        objectName: "hour"
        visible: view.notice.canHour
        text: qsTr("Postpone 1 hour")
        Accessible.name: qsTr("Postpone the restart by one hour")
        onClicked: view.notice.postponeHour()
    }
    UButton {
        objectName: "latest"
        visible: view.notice.canLatest
        text: qsTr("Postpone to %1").arg(view.notice.latest)
        Accessible.name: qsTr("Postpone the restart to %1, the latest possible").arg(view.notice.latest)
        onClicked: view.notice.postponeLatest()
    }
    UButton {
        objectName: "close"
        kind: "main"
        focus: true
        text: qsTr("Close")
        Accessible.name: qsTr("Close this notice")
        onClicked: view.notice.close()
    }
}
