pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Catalog

// One category, collection or smart group: what is in it, and changing it.
Item {
    id: pane
    required property SortingDesk desk
    Flickable {
        id: flick
        visible: pane.desk.state === SortingDesk.Shown
        anchors.fill: parent
        contentHeight: all.height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            x: Theme.pad
            width: flick.width - 2 * x
            topPadding: 10
            spacing: 8
            UText {
                objectName: "sortingName"
                width: parent.width
                text: pane.desk.name
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            UText {
                width: parent.width
                text: pane.desk.kindText
                color: Theme.muted
            }
            UText {
                objectName: "sortingAbout"
                width: parent.width
                visible: text !== ""
                text: pane.desk.about
            }
            USelectable {
                objectName: "sortingWhere"
                width: parent.width
                visible: text !== ""
                text: pane.desk.where
                font.family: Theme.mono
                wrapMode: TextEdit.Wrap
                Accessible.name: qsTr("Condition")
            }
            Flow {
                width: parent.width
                spacing: 8
                UButton {
                    objectName: "editSorting"
                    kind: "main"
                    text: qsTr("Edit…")
                    Accessible.name: qsTr("Edit %1").arg(pane.desk.name)
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.edit()
                }
                UButton {
                    objectName: "showGroup"
                    visible: pane.desk.showsMachines
                    text: qsTr("Show machines")
                    onClicked: pane.desk.showMachines()
                }
                UButton {
                    objectName: "removeSorting"
                    text: qsTr("Remove…")
                    Accessible.name: qsTr("Remove %1").arg(pane.desk.name)
                    enabled: pane.desk.whyNotRemove === ""
                    why: pane.desk.whyNotRemove
                    onClicked: pane.desk.remove()
                }
                UButton {
                    objectName: "moveUp"
                    visible: pane.desk.ordered
                    kind: "quiet"
                    text: qsTr("Move up")
                    enabled: pane.desk.canUp
                    onClicked: pane.desk.move(-1)
                }
                UButton {
                    objectName: "moveDown"
                    visible: pane.desk.ordered
                    kind: "quiet"
                    text: qsTr("Move down")
                    enabled: pane.desk.canDown
                    onClicked: pane.desk.move(1)
                }
                UInfo {
                    visible: pane.desk.ordered
                    about: qsTr("the order")
                    words: qsTr("When two categories set the same setting for a machine, the lower one counts.")
                }
            }
            UText {
                objectName: "whyNotRemove"
                width: parent.width
                visible: text !== ""
                text: pane.desk.whyNotRemove
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Column {
                x: -Theme.pad
                width: flick.width
                visible: pane.desk.holdsTitle !== ""
                GroupHeading {
                    text: pane.desk.holdsTitle
                }
                Repeater {
                    model: pane.desk.holds
                    UListRow {
                        required text
                        required line
                        objectName: "held-" + key
                        width: flick.width
                        focusPolicy: Qt.StrongFocus
                        ring: visualFocus
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        Accessible.role: Accessible.Button
                        onClicked: pane.desk.open(key)
                        UFocus {
                            shown: parent.visualFocus
                        }
                    }
                }
                UText {
                    objectName: "holdsNothing"
                    x: Theme.pad
                    width: parent.width - 2 * x
                    topPadding: 6
                    visible: text !== ""
                    text: pane.desk.nothing
                    color: Theme.muted
                }
            }
        }
    }
    UEmpty {
        objectName: "noSorting"
        anchors.fill: parent
        visible: !flick.visible
        glyph: pane.desk.state === SortingDesk.Failed ? UIcon.Alert : UIcon.Folder
        title: pane.desk.title
        text: pane.desk.words
        action: pane.desk.state === SortingDesk.Failed ? qsTr("Try again") : ""
        onTriggered: pane.desk.retry()
    }
}
