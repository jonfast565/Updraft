import QtQuick
import Updraft.Style

// How screens of machines are shown here.
Column {
    id: page
    required property SettingsDesk desk
    topPadding: 10
    Row {
        x: Theme.pad
        width: parent.width - 2 * x
        spacing: 4
        USwitch {
            objectName: "lighterSessions"
            width: Math.min(implicitWidth, parent.width - why.width - parent.spacing)
            text: qsTr("Lighter sessions")
            checked: page.desk.lighterSessions
            Keys.onReturnPressed: click()
            onToggled: page.desk.lighterSessions = checked
        }
        UInfo {
            id: why
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: -3               // level with the switch, which sits at the top
            about: qsTr("lighter sessions")
            words: qsTr("Sends less data, for slow lines, and the pointer follows your hand without waiting. The picture stays as sharp. It counts from the next session, and the machine's agent must support it.")
        }
    }
}
