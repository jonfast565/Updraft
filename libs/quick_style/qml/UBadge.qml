import QtQuick

// A state in a word, with a dot: never colour alone.
Item {
    id: badge
    property alias text: words.text
    property int tone: 1
    implicitWidth: row.implicitWidth
    implicitHeight: 18
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        Rectangle {
            width: 7
            height: 7
            color: Theme.tones[badge.tone]
            anchors.verticalCenter: parent.verticalCenter
        }
        UText {
            id: words
            font.pixelSize: Theme.small
            font.weight: Font.Medium
            color: Theme.tones[badge.tone]
            wrapMode: Text.NoWrap
        }
    }
}
