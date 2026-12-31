import QtQuick

// A name and what it is, in two columns with a line under them.
Item {
    id: fact
    property string name
    property string value
    property int tone: 0
    width: parent?.width ?? 0
    implicitHeight: Math.max(first.height, second.height) + 9
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("%1: %2").arg(name).arg(value)
    UText {
        id: first
        x: Theme.pad
        y: 4
        width: parent.width * 0.42 - x
        text: fact.name
        color: Theme.muted
    }
    USelectable {
        id: second
        x: parent.width * 0.42 + 8
        y: 4
        width: parent.width - x - Theme.pad
        text: fact.value
        activeFocusOnTab: false
        color: fact.tone > 1 ? Theme.tones[fact.tone] : Theme.ink
        wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
