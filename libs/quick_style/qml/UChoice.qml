pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// A few choices side by side, one of them on.
Rectangle {
    id: choice
    property var options: []
    property int current: 0
    property string name
    signal picked(int index)
    implicitWidth: row.implicitWidth + 4
    implicitHeight: Theme.control
    radius: 7
    color: Theme.hover
    Accessible.role: Accessible.PageTabList
    Accessible.name: name
    Row {
        id: row
        x: 2
        y: 2
        Repeater {
            model: choice.options
            T.AbstractButton {
                id: option
                required property int index
                required property string modelData
                objectName: "choice" + index
                text: modelData
                implicitWidth: words.implicitWidth + 16
                implicitHeight: 24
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
                background: Rectangle { radius: 5; color: option.checked ? Theme.page : "transparent"; UFocus { shown: option.visualFocus } }
            }
        }
    }
}
