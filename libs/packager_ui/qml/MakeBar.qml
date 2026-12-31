import QtQuick
import Updraft.Style

// The main button with where the result goes beside it, or why it is off. While it works: how far it is.
Rectangle {
    id: foot
    required property PackagerDesk desk
    readonly property bool making: desk.stage === PackagerDesk.Making
    height: Math.max(48, line.implicitHeight + 14, work.implicitHeight + 14)
    color: Theme.page
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    Item {
        id: line
        visible: !foot.making
        anchors {
            left: parent.left
            right: parent.right
            leftMargin: Theme.pad
            rightMargin: Theme.pad
            verticalCenter: parent.verticalCenter
        }
        implicitHeight: Math.max(words.height, make.height)
        height: implicitHeight
        onVisibleChanged: {
            if (visible) {
                make.forceActiveFocus();
            }
        }
        UText {
            id: words
            objectName: "where"
            anchors {
                left: parent.left
                right: make.left
                rightMargin: 12
                verticalCenter: parent.verticalCenter
            }
            text: foot.desk.whyNot !== "" ? foot.desk.whyNot : foot.desk.destination
            color: Theme.muted
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        UButton {
            id: make
            objectName: "make"
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            kind: "main"
            text: foot.desk.verb
            enabled: foot.desk.whyNot === ""
            why: foot.desk.whyNot
            Accessible.description: words.text
            onClicked: foot.desk.make()
        }
    }
    WorkLine {
        id: work
        visible: foot.making
        anchors {
            left: parent.left
            right: parent.right
            leftMargin: Theme.pad
            rightMargin: Theme.pad
            verticalCenter: parent.verticalCenter
        }
        desk: foot.desk
    }
}
