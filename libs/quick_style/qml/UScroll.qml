import QtQuick
import QtQuick.Templates as T

T.ScrollBar {
    id: bar
    implicitWidth: 10
    padding: 2
    policy: T.ScrollBar.AsNeeded
    visible: size < 1
    minimumSize: 0.1
    contentItem: Rectangle {
        implicitWidth: 6
        color: Theme.edge
        opacity: bar.active || bar.hovered ? 0.8 : 0.35
    }
}
