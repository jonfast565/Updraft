pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What this console tells about. Each switch applies at once.
Column {
    id: page
    required property NoticesDesk desk
    topPadding: 10
    USwitch {
        objectName: "mute"
        visible: page.desk.there
        x: Theme.pad
        width: parent.width - 2 * x
        text: qsTr("Mute all notifications")
        checked: page.desk.muted
        Keys.onReturnPressed: click()
        onToggled: page.desk.muted = checked
    }
    UText {
        objectName: "noticesSaid"
        x: Theme.pad
        width: parent.width - 2 * x
        bottomPadding: 8
        text: page.desk.words
        color: Theme.muted
        font.pixelSize: Theme.small
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    Repeater {
        model: page.desk.kinds
        Column {
            id: kind
            required property string key
            required property string title
            required property string hint
            required property bool wanted
            width: page.width
            topPadding: 4
            spacing: 4
            USwitch {
                objectName: "notify:" + kind.key
                x: Theme.pad
                width: parent.width - 2 * x
                text: kind.title
                hint: kind.hint
                enabled: !page.desk.muted
                checked: kind.wanted
                Keys.onReturnPressed: click()
                onToggled: page.desk.set(kind.key, checked)
            }
            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
}
