import QtQuick
import QtQuick.Templates as T

// A value to pull, with the number beside it. `value` is the model's; `wanted` says what the person chose.
T.Slider {
    id: control
    property string name
    signal wanted(double value)
    implicitWidth: 240
    implicitHeight: Theme.control
    rightPadding: 52
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    onMoved: wanted(value)
    Accessible.name: qsTr("%1: %2%").arg(name).arg(Math.round(value * 100))
    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: (control.height - height) / 2
        width: 10
        height: 18
        color: control.enabled ? (control.pressed || control.hovered ? Theme.accent : Theme.ink) : Theme.muted
        UFocus {
            shown: control.visualFocus
        }
    }
    background: Item {
        Rectangle {
            y: (parent.height - height) / 2
            width: control.availableWidth
            height: 2
            color: Theme.edge
            Rectangle {
                width: control.visualPosition * parent.width
                height: parent.height
                color: control.enabled ? Theme.accent : Theme.muted
            }
        }
        UText {
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            text: Math.round(control.value * 100) + "%"
            color: control.enabled ? Theme.ink : Theme.muted
            wrapMode: Text.NoWrap
            Accessible.ignored: true
        }
    }
}
