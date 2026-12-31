pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Forms

// What a machine printed, as it comes in: it stays at the end for who is there.
Item {
    id: view
    required property OutputFeed feed
    property string name: qsTr("Output")
    Column {
        id: head
        width: parent.width
        spacing: 4
        bottomPadding: sealed.visible || acts.visible ? 6 : 0
        ToneNote {
            id: sealed
            objectName: "outputSeal"
            width: parent.width
            text: view.feed.sealNote
            tone: view.feed.sealTone
        }
        Row {
            id: acts
            visible: view.feed.locked || view.feed.hasFiles
            spacing: 8
            UButton {
                objectName: "openKey"
                visible: view.feed.locked
                text: qsTr("Open with key…")
                onClicked: view.feed.openKey()
            }
            UButton {
                objectName: "saveFiles"
                visible: view.feed.hasFiles
                text: qsTr("Save files…")
                onClicked: view.feed.saveFiles()
            }
        }
    }
    Rectangle {
        anchors {
            left: parent.left
            right: parent.right
            top: head.bottom
            bottom: foot.top
        }
        color: Theme.ground
        border {
            width: 1
            color: Theme.line
        }
        Flickable {
            id: flick
            property bool atEnd: true
            anchors {
                fill: parent
                margins: 1
            }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: words.height + 12
            onMovementEnded: atEnd = contentY + height >= contentHeight - 4
            onContentHeightChanged: {
                if (atEnd) {
                    contentY = Math.max(0, contentHeight - height);
                }
            }
            T.ScrollBar.vertical: UScroll {
                onPressedChanged: {
                    if (!pressed) {
                        flick.atEnd = flick.contentY + flick.height >= flick.contentHeight - 4;
                    }
                }
            }
            USelectable {
                id: words
                objectName: "output"
                x: 8
                y: 6
                width: parent.width - 16
                font.family: Theme.mono
                font.pixelSize: Theme.small
                wrapMode: TextEdit.WrapAnywhere
                Accessible.name: view.name
            }
        }
        UText {
            objectName: "blank"
            visible: text !== ""
            x: 9
            y: 7
            text: view.feed.blank
            font.pixelSize: Theme.small
            color: Theme.muted
        }
        OutputDocument {
            area: words
            chunks: view.feed.chunks
            colors: Theme.terminal
        }
        Connections {
            target: view.feed
            function onGrew(): void {
                if (view.feed.chunks.length === 0) {
                    flick.atEnd = true;
                }
            }
        }
    }
    ToneNote {
        id: foot
        objectName: "outputNote"
        anchors.bottom: parent.bottom
        width: parent.width
        height: visible ? implicitHeight + 6 : 0
        text: view.feed.note
        tone: view.feed.noteTone
    }
}
