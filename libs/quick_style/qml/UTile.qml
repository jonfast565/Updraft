import QtQuick

// What stands for a product: its first letter on a colour made from its name.
Rectangle {
    id: tile
    property string name
    property int hue: 0
    property int glyph: UIcon.None     // instead of the letter
    implicitWidth: 36
    implicitHeight: 36
    radius: Math.round(width / 4)
    color: Theme.hues[hue]
    UText {
        anchors.centerIn: parent
        visible: tile.glyph === UIcon.None
        text: tile.name.charAt(0).toUpperCase()
        color: "white"
        font.pixelSize: Math.round(tile.width * 0.5)
        font.weight: Font.DemiBold
        Accessible.ignored: true
    }
    UIcon { anchors.centerIn: parent; width: tile.width * 0.55; height: width; name: tile.glyph; color: "white" }
}
