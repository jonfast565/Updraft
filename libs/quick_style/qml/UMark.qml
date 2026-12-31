import QtQuick

// What stands for a piece of software: its own picture, or a tile while it has none.
Item {
    id: mark
    property alias picture: own.image
    property string name
    property int hue: 0
    property int glyph: UIcon.None
    implicitWidth: 26
    implicitHeight: 26
    UPicture {
        id: own
        anchors.fill: parent
        visible: !empty
    }
    UTile {
        anchors.fill: parent
        visible: own.empty
        name: mark.name
        hue: mark.hue
        glyph: mark.glyph
    }
}
