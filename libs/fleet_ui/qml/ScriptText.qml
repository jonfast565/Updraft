pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Code

// The text of a script to read: colored for its language, never to be changed here.
Rectangle {
    id: view
    property string text
    property string language
    property string blank         // in place of it
    color: Theme.ground
    border {
        width: 1
        color: Theme.line
    }
    onTextChanged: {
        doc.setText(text);
        flick.contentY = 0;
        flick.contentX = 0;
    }
    Component.onCompleted: doc.setText(text)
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
            objectName: "scriptText"
            x: 8
            y: 6
            width: Math.max(implicitWidth, flick.width - 16)
            font.family: Theme.mono
            font.pixelSize: Theme.small
            wrapMode: TextEdit.NoWrap
            Accessible.name: qsTr("Script")
        }
    }
    ScriptDocument {
        id: doc
        area: words
        interpreter: view.language
        dark: Theme.dark
    }
    UText {
        objectName: "noScript"
        visible: text !== ""
        x: 9
        y: 7
        width: parent.width - 18
        text: view.blank
        font.pixelSize: Theme.small
        color: Theme.muted
    }
}
