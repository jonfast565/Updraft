pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// A few choices side by side, one of them on. The line under them goes through the whole area they are in.
Item {
    id: choice
    property var options: []
    property int current: 0
    property string name
    property string part: "choice"   // what its choices are found by, where two of these are on screen
    property real beyond: 0          // how far that area reaches past the parent on each side: its margin
    property bool wraps: false       // those that don't fit go on in the next row
    signal picked(int index)
    implicitWidth: row.implicitWidth
    implicitHeight: wraps ? row.height : Theme.control
    Accessible.role: Accessible.PageTabList
    Accessible.name: name
    Rectangle {
        anchors.bottom: parent.bottom
        x: -choice.x - choice.beyond
        width: (choice.parent?.width ?? 0) + 2 * choice.beyond
        height: 1
        color: Theme.line
    }
    function go(to: int): void {
        if (to < 0 || to >= all.count) {
            return;
        }
        all.itemAt(to).forceActiveFocus(Qt.TabFocusReason);
        picked(to);
    }
    Flow {
        id: row
        Binding on width {
            when: choice.wraps
            value: choice.width
        }
        Repeater {
            id: all
            model: choice.options.length   // not the texts: a new count in one would make all of them anew, and the keyboard would lose its place
            T.AbstractButton {
                id: option
                required property int index
                objectName: choice.part + index
                text: choice.options[index] ?? ""
                implicitWidth: words.implicitWidth + 16
                implicitHeight: Theme.control
                height: choice.wraps ? Theme.control : choice.height
                focusPolicy: Qt.StrongFocus
                checked: index === choice.current
                onClicked: choice.picked(index)
                Keys.onReturnPressed: event => {
                    if (!event.isAutoRepeat) {
                        click();
                    }
                }
                Keys.onEnterPressed: event => {
                    if (!event.isAutoRepeat) {
                        click();
                    }
                }
                Keys.onLeftPressed: choice.go(index - 1)
                Keys.onRightPressed: choice.go(index + 1)
                Accessible.role: Accessible.PageTab
                Accessible.name: text
                Accessible.selected: checked
                Accessible.onPressAction: {
                    if (enabled) {
                        click();
                    }
                }   // as in NavItem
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
                    Rectangle {
                        visible: option.checked
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 2
                        color: Theme.accent
                    }
                    UFocus {
                        anchors.margins: 0
                        shown: option.visualFocus
                    }
                }
            }
        }
    }
}
