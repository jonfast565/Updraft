pragma ComponentBehavior: Bound
import QtQuick

// A few short facts, each with a dot before it; what goes on in a second line stands under the first.
Column {
    id: list
    property var points: []
    property color color: Theme.ink
    spacing: 4
    Repeater {
        model: list.points
        Item {
            id: point
            required property string modelData
            width: list.width
            height: words.height
            Rectangle {
                x: 2
                y: Math.round(Theme.body * 0.65)
                width: 4
                height: 4
                color: list.color
            }
            UText {
                id: words
                objectName: "point"
                x: 14
                width: parent.width - x
                text: point.modelData
                color: list.color
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }
    }
}
