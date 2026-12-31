pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// What is wrong, how much of it, and where the cursor is. Without problems the room is the script's.
Item {
    id: foot
    required property IdeDesk desk
    property int most: 160
    height: found.height + line.height
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    UGrip {
        id: edge
        objectName: "problemsEdge"
        visible: found.visible
        flat: true
        after: true
        keptAs: "problems"
        about: qsTr("Height of the problems")
        at: 0
        standard: Math.min(found.contentHeight, foot.most)
        least: 26
        most: Math.min(found.contentHeight, 2.5 * foot.most)
    }
    ListView {
        id: found
        objectName: "problems"
        y: 1
        visible: count > 0
        width: parent.width
        height: visible ? edge.size : 0
        clip: true
        activeFocusOnTab: visible
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: true
        model: foot.desk.problems
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Problems")
        T.ScrollBar.vertical: UScroll {}
        function go(at: int): void {
            const p = foot.desk.problems[at];
            if (p && p.line > 0) {
                foot.desk.goToLine(p.line);
            }
        }
        Keys.onReturnPressed: go(currentIndex)
        Keys.onEnterPressed: go(currentIndex)
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool here: modelData.line > 0
            objectName: "problem" + index
            width: ListView.view.width
            height: Math.max(26, words.implicitHeight + 8)
            Accessible.role: Accessible.ListItem
            Accessible.name: words.text
            Accessible.selected: ListView.isCurrentItem
            Rectangle {
                anchors.fill: parent
                color: over.hovered && row.here ? Theme.hover : "transparent"
                UFocus {
                    anchors.margins: 0
                    shown: row.ListView.isCurrentItem && found.activeFocus
                }
            }
            UIcon {
                id: mark
                x: Theme.pad
                anchors.verticalCenter: parent.verticalCenter
                width: 16
                height: 16
                name: UIcon.Alert
                color: Theme.tones[row.modelData.tone]
            }
            UText {
                id: words
                anchors {
                    left: mark.right
                    leftMargin: 8
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                text: row.modelData.text
                Accessible.ignored: true
            }
            HoverHandler {
                id: over
                cursorShape: row.here ? Qt.PointingHandCursor : Qt.ArrowCursor
            }
            TapHandler {
                onTapped: {
                    found.currentIndex = row.index;
                    found.go(row.index);
                }
            }
        }
    }
    Item {
        id: line
        anchors.bottom: parent.bottom
        width: parent.width
        height: Theme.control + 4
        Rectangle {
            visible: found.visible
            width: parent.width
            height: 1
            color: Theme.line
        }
        UBadge {
            objectName: "count"
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: foot.desk.count
            tone: foot.desk.countTone
        }
        Row {
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            spacing: 10
            UButton {
                objectName: "asForm"
                visible: foot.desk.place === IdeDesk.Script && foot.desk.formHere
                kind: "quiet"
                text: qsTr("Edit as form")
                onClicked: foot.desk.openForm()
            }
            UButton {
                objectName: "asScript"
                visible: foot.desk.place !== IdeDesk.Script
                kind: "quiet"
                text: qsTr("Show in script")
                onClicked: foot.desk.showScript()
            }
            UText {
                objectName: "position"
                visible: foot.desk.place === IdeDesk.Script
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                text: foot.desk.position
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
    }
}
