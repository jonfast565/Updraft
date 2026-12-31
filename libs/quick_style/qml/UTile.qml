import QtQuick

// What stands for a product: its first letter in a frame, both in a colour made from its name.
Rectangle {
    id: tile
    property string name
    property int hue: 0
    property int glyph: UIcon.None     // instead of the letter
    implicitWidth: 26
    implicitHeight: 26
    color: "transparent"
    border.width: 1
    border.color: Theme.hues[hue]
    UText {
        anchors.centerIn: parent
        visible: tile.glyph === UIcon.None
        text: tile.name.charAt(0).toUpperCase()
        color: Theme.hues[tile.hue]
        font.pixelSize: Math.round(tile.width * 0.5)   // a picture of a letter: it goes by the tile
        font.weight: Font.DemiBold
        Accessible.ignored: true
    }
    UIcon {
        anchors.centerIn: parent
        width: tile.width * 0.55
        height: width
        name: tile.glyph
        color: Theme.hues[tile.hue]
    }
}
