pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// A few choices side by side, one of them on.
Item {
    id: choice
    property var options: []
    property int current: 0
    property string name
    property string part: "choice"   // what its choices are found by, where two of these are on screen
    signal picked(int index)
    implicitWidth: row.implicitWidth
    implicitHeight: Theme.control
    Accessible.role: Accessible.PageTabList
    Accessible.name: name
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
    Row {
        id: row
        Repeater {
            model: choice.options
            T.AbstractButton {
                id: option
                required property int index
                required property string modelData
                objectName: choice.part + index
                text: modelData
                implicitWidth: words.implicitWidth + 16
                implicitHeight: Theme.control
                focusPolicy: Qt.StrongFocus
                checked: index === choice.current
                onClicked: choice.picked(index)
                Accessible.role: Accessible.PageTab
                Accessible.name: text
                Accessible.selected: checked
                contentItem: UText {
                    id: words
                    text: option.text
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.NoWrap
                    font.weight: option.checked ? Font.DemiBold : Font.Normal
                    color: option.checked ? Theme.ink : Theme.muted
                }
                background: Item {
                    Rectangle { visible: option.checked; anchors.bottom: parent.bottom; width: parent.width; height: 2; color: Theme.accent }
                    UFocus { anchors.margins: 0; shown: option.visualFocus }
                }
            }
        }
    }
}
