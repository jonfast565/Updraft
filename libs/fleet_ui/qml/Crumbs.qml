pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The way to a folder, each part to click. When it is too long its end is what shows.
Flickable {
    id: view
    property var crumbs: []      // {text, path}
    signal picked(string path)
    objectName: "crumbs"
    contentWidth: parts.width
    contentX: Math.max(0, contentWidth - width)
    clip: true
    interactive: contentWidth > width
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.HorizontalFlick
    Row {
        id: parts
        height: view.height
        Repeater {
            model: view.crumbs
            Row {
                id: part
                required property var modelData
                required property int index
                readonly property bool last: index === view.crumbs.length - 1
                height: parts.height
                UText {
                    visible: part.index > 0
                    anchors.verticalCenter: parent.verticalCenter
                    text: "›"
                    color: Theme.muted
                    Accessible.ignored: true
                }
                T.AbstractButton {
                    id: button
                    objectName: "crumb" + part.index
                    anchors.verticalCenter: parent.verticalCenter
                    implicitWidth: words.implicitWidth + 12
                    implicitHeight: Theme.control
                    text: part.modelData.text
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    Accessible.name: qsTr("Folder %1").arg(text)
                    onClicked: view.picked(part.modelData.path)
                    contentItem: UText {
                        id: words
                        text: button.text
                        font.weight: part.last ? Font.DemiBold : Font.Normal
                        color: part.last ? Theme.ink : Theme.muted
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        wrapMode: Text.NoWrap
                    }
                    background: Rectangle {
                        color: button.hovered ? Theme.hover : "transparent"
                        UFocus {
                            shown: button.visualFocus
                        }
                    }
                }
            }
        }
    }
}
