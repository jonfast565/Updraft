import QtQuick

// A state in a word, with a dot: never colour alone.
Rectangle {
    id: badge
    property alias text: words.text
    property int tone: 1
    implicitWidth: row.implicitWidth + 16
    implicitHeight: 22
    radius: 11
    color: Theme.tints[tone]
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        Rectangle { width: 6; height: 6; radius: 3; color: Theme.tones[badge.tone]; anchors.verticalCenter: parent.verticalCenter }
        UText { id: words; font.pixelSize: Theme.small; font.weight: Font.Medium; color: Theme.tones[badge.tone]; wrapMode: Text.NoWrap }
    }
}
