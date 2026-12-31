pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Text to read and copy from, as it is: lines are not broken. More of the same leaves the reader's place alone.
Rectangle {
    id: view
    property string name
    property string text
    property string about          // whose it is: another one is read from its beginning
    onAboutChanged: {
        flick.contentY = 0;
        flick.contentX = 0;
    }
    color: Theme.ground
    border {
        width: 1
        color: Theme.line
    }
    Flickable {
        id: flick
        anchors {
            fill: parent
            margins: 1
        }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: words.width + 16
        contentHeight: words.height + 12
        T.ScrollBar.vertical: UScroll {}
        T.ScrollBar.horizontal: UScroll {
            orientation: Qt.Horizontal
            implicitHeight: 10
        }
        USelectable {
            id: words
            objectName: view.objectName + "Text"
            x: 8
            y: 6
            width: Math.max(implicitWidth, flick.width - 16)
            text: view.text
            font.family: Theme.mono
            font.pixelSize: Theme.small
            wrapMode: TextEdit.NoWrap
            Accessible.name: view.name
        }
    }
}
