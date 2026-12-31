import QtQuick
import Updraft.Style

// A line with its tone as a mark in front, gone when there is nothing to say.
Item {
    id: note
    property alias text: words.text
    property int tone: 1
    visible: text !== ""
    implicitHeight: visible ? words.height : 0
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    Rectangle {
        visible: note.tone < 4
        width: 7
        height: 7
        x: 1
        y: 5
        color: Theme.tones[note.tone]
    }
    UIcon {
        visible: note.tone >= 4
        width: 14
        height: 14
        x: -2
        y: 1
        name: UIcon.Alert
        color: Theme.tones[note.tone]
    }
    UText {
        id: words
        x: 15
        width: parent.width - x
        font.pixelSize: Theme.small
        color: note.tone > 1 ? Theme.tones[note.tone] : Theme.muted
        Accessible.ignored: true
    }
}
