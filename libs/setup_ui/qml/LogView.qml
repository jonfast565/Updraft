pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The activity log: its end, unless somebody scrolled up in it.
Item {
    id: view
    required property ActivityLog log
    Rectangle {
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            bottom: tools.top
            bottomMargin: 4
        }
        color: "transparent"
        border.width: list.activeFocus ? 2 : 1
        border.color: list.activeFocus ? Theme.accent : Theme.line
        ListView {
            id: list
            property bool follows: true
            objectName: "log"
            anchors {
                fill: parent
                margins: 8
            }
            clip: true
            activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds
            model: view.log
            Accessible.role: Accessible.List
            Accessible.name: qsTranslate("QObject", "Activity log")
            T.ScrollBar.vertical: UScroll {}
            onCountChanged: {
                if (follows) {
                    Qt.callLater(positionViewAtEnd);
                }
            }
            onHeightChanged: {
                if (follows) {
                    Qt.callLater(positionViewAtEnd);
                }
            }
            onMovementEnded: follows = atYEnd
            Keys.onUpPressed: {
                follows = false;
                contentY = Math.max(originY, contentY - 40);
            }
            Keys.onDownPressed: {
                contentY = Math.max(originY, Math.min(originY + contentHeight - height, contentY + 40));
                follows = atYEnd;
            }
            delegate: UText {
                required property string line
                required property int tone
                width: ListView.view.width - 12
                text: line
                color: Theme.tones[tone]
                font.family: Theme.mono
                font.pixelSize: Theme.small
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                Accessible.role: Accessible.ListItem
                Accessible.name: line
            }
        }
    }
    Row {
        id: tools
        x: -7
        anchors.bottom: parent.bottom
        UButton {
            objectName: "copyLog"
            kind: "quiet"
            glyph: UIcon.Copy
            text: qsTranslate("QObject", "Copy log")
            onClicked: view.log.copy()
        }
        UButton {
            objectName: "saveLog"
            kind: "quiet"
            glyph: UIcon.Update
            text: qsTranslate("QObject", "Save log…")
            onClicked: view.log.save()
        }
        UButton {
            objectName: "logFolder"
            visible: view.log.hasFile
            kind: "quiet"
            glyph: UIcon.Folder
            text: qsTranslate("QObject", "Open log folder")
            onClicked: view.log.openFolder()
        }
    }
    UText {
        objectName: "logProblem"
        anchors {
            left: tools.right
            leftMargin: 8
            right: parent.right
            verticalCenter: tools.verticalCenter
        }
        text: view.log.problem
        color: Theme.tones[5]
        elide: Text.ElideMiddle
        wrapMode: Text.NoWrap
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
