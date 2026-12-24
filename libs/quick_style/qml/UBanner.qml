import QtQuick

// One message over the page, with a way to put it away.
Rectangle {
    id: banner
    property string text
    property int tone: 1
    signal dismissed
    visible: text !== ""
    implicitHeight: row.implicitHeight + 4
    color: Theme.tints[tone]
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text
    Item {
        id: row
        implicitHeight: Math.max(words.height, close.height)
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: Theme.pad; rightMargin: 6 }
        UIcon { id: mark; anchors.verticalCenter: parent.verticalCenter; name: banner.tone >= 4 ? UIcon.Alert : UIcon.Info; color: Theme.tones[banner.tone] }
        USelectable { id: words; objectName: "bannerText"; anchors { left: mark.right; right: close.left; margins: 8; verticalCenter: parent.verticalCenter } text: banner.text }
        UIconButton { id: close; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: qsTr("Dismiss"); glyph: UIcon.Cancel; onClicked: banner.dismissed() }
    }
}
