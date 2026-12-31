import QtQuick

// A list or page with nothing on it says why, and what to do about it.
Item {
    id: empty
    property alias title: heading.text
    property alias text: words.text
    property int glyph: UIcon.Package
    property string action
    property string second           // another way
    signal triggered
    signal secondTriggered
    implicitHeight: column.implicitHeight
    Column {
        id: column
        anchors.centerIn: parent
        width: Math.min(300, empty.width - 32)
        spacing: 6
        UIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 28
            height: 28
            name: empty.glyph
            color: Theme.muted
        }
        UText {
            id: heading
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            font.weight: Font.DemiBold
        }
        UText {
            id: words
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            color: Theme.muted
        }
        UButton {
            objectName: "emptyAction"
            visible: empty.action !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            text: empty.action
            onClicked: empty.triggered()
        }
        UButton {
            objectName: "emptySecond"
            visible: empty.second !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            kind: "quiet"
            text: empty.second
            onClicked: empty.secondTriggered()
        }
    }
}
