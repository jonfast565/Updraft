pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Machines to tick, each with what it reported. The arrow keys move, Space ticks, Return opens the machine.
ListView {
    id: list
    property string name
    signal toggled(string key)
    signal opened(string key)
    clip: true
    activeFocusOnTab: true
    keyNavigationEnabled: true
    boundsBehavior: Flickable.StopAtBounds
    highlightFollowsCurrentItem: false
    Accessible.role: Accessible.List
    Accessible.name: name
    T.ScrollBar.vertical: UScroll {}
    Keys.onSpacePressed: {
        if (currentItem) {
            toggled((currentItem as Machine).key);
        }
    }
    Keys.onReturnPressed: {
        if (currentItem) {
            opened((currentItem as Machine).key);
        }
    }
    Keys.onEnterPressed: {
        if (currentItem) {
            opened((currentItem as Machine).key);
        }
    }
    component Machine: T.AbstractButton {
        id: row
        required property string key
        required property int index
        required property string line
        required property string end
        required property bool ticked
        width: list.width
        implicitHeight: words.height + 12
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        onClicked: {
            list.forceActiveFocus(Qt.MouseFocusReason);
            list.currentIndex = index;
            list.toggled(key);
        }
        Accessible.role: Accessible.CheckBox
        Accessible.name: [text, end, line].filter(s => s !== "").join(", ")
        Accessible.checkable: true
        Accessible.checked: ticked
        contentItem: Item {
            UButton {
                id: open
                objectName: "open-" + row.key
                anchors {
                    right: parent.right
                    rightMargin: 4
                }
                y: 4
                kind: "quiet"
                focusPolicy: Qt.NoFocus
                text: qsTr("Open")
                Accessible.name: qsTr("Open %1").arg(row.text)
                onClicked: list.opened(row.key)
            }
            UTick {
                x: Theme.pad
                y: 7
                on: row.ticked
                text: row.text
                Accessible.ignored: true
                onClicked: row.clicked()
            }
            Column {
                id: words
                x: Theme.pad + 24
                y: 6
                width: open.x - x - 6
                Item {
                    width: parent.width
                    height: called.height
                    UText {
                        id: called
                        width: parent.width - last.width - 10
                        text: row.text
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                    }
                    UText {
                        id: last
                        anchors {
                            right: parent.right
                            baseline: called.baseline
                        }
                        text: row.end
                        font.pixelSize: Theme.small
                        color: Theme.muted
                        wrapMode: Text.NoWrap
                    }
                }
                UText {
                    width: parent.width
                    visible: text !== ""
                    text: row.line
                    font.pixelSize: Theme.small
                    color: Theme.muted
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                }
            }
        }
        background: Rectangle {
            color: row.ticked ? Theme.selected : row.hovered ? Theme.hover : "transparent"
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
            Rectangle {
                anchors.fill: parent
                visible: list.activeFocus && row.ListView.isCurrentItem
                color: "transparent"
                border {
                    width: 1
                    color: Theme.accent
                }
            }
        }
    }
    delegate: Machine {
        required text
        objectName: "machine-" + key
    }
}
