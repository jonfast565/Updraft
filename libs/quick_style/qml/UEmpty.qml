import QtQuick

// A list or page with nothing on it says why, and what to do about it.
Item {
    id: empty
    property alias title: heading.text
    property alias text: words.text
    property int glyph: UIcon.Package
    property string action
    signal triggered
    implicitHeight: column.implicitHeight
    Column {
        id: column
        anchors.centerIn: parent
        width: Math.min(300, empty.width - 32)
        spacing: 8
        Item {
            width: parent.width
            height: 72
            ULift { anchors.centerIn: parent; width: 150; height: 72; rise: 1; color: Theme.tints[2]; track: Theme.tints[2] }
            Rectangle {
                anchors.centerIn: parent
                width: 44; height: 44; radius: 12
                color: Theme.tints[2]
                UIcon { anchors.centerIn: parent; width: 24; height: 24; name: empty.glyph; color: Theme.accent }
            }
        }
        UText { id: heading; width: parent.width; horizontalAlignment: Text.AlignHCenter; font.pixelSize: Theme.lead; font.weight: Font.DemiBold }
        UText { id: words; width: parent.width; horizontalAlignment: Text.AlignHCenter; color: Theme.muted }
        UButton { visible: empty.action !== ""; anchors.horizontalCenter: parent.horizontalCenter; text: empty.action; onClicked: empty.triggered() }
    }
}
