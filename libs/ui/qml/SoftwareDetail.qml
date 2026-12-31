pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// One package: what it is, how it stands here, and what can be done with it.
Item {
    id: view
    required property SoftwareDesk software
    property bool beside: false
    signal closed
    function begin(): void {
        back.forceActiveFocus(Qt.TabFocusReason);
    }
    Keys.onEscapePressed: closed()
    Accessible.role: Accessible.Pane
    Accessible.name: software.name

    Rectangle {
        visible: view.beside
        z: 1
        width: 1
        height: parent.height
        color: Theme.line
    }
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UButton {
            id: back
            objectName: "back"
            x: 6
            anchors.verticalCenter: parent.verticalCenter
            visible: !view.beside
            kind: "quiet"
            text: qsTr("All software")
            glyph: UIcon.Rollback
            onClicked: view.closed()
        }
        UIconButton {
            objectName: "closePackage"
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            visible: view.beside
            text: qsTr("Close")
            glyph: UIcon.Cancel
            onClicked: view.closed()
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    Flickable {
        id: flick
        anchors {
            left: parent.left
            right: parent.right
            top: header.bottom
            bottom: parent.bottom
        }
        contentHeight: column.height + Theme.pad
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: column
            width: flick.width
            topPadding: 12
            spacing: 12
            Item {
                x: Theme.pad
                width: parent.width - 2 * Theme.pad
                height: Math.max(mark.height, words.height)
                UMark {
                    id: mark
                    width: 48
                    height: 48
                    picture: view.software.picture
                    name: view.software.name
                    hue: view.software.hue
                    glyph: view.software.glyph
                }
                Column {
                    id: words
                    anchors {
                        left: mark.right
                        leftMargin: 12
                        right: parent.right
                        verticalCenter: mark.height > height ? mark.verticalCenter : undefined
                    }
                    spacing: 2
                    UText {
                        objectName: "packageName"
                        width: parent.width
                        text: view.software.name
                        font.pixelSize: Theme.title
                        font.weight: Font.Bold
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Flow {
                        width: parent.width
                        spacing: 8
                        UText {
                            visible: text !== ""
                            text: view.software.publisher
                            color: Theme.muted
                        }
                        UBadge {
                            objectName: "packageState"
                            text: view.software.state
                            tone: view.software.tone
                        }
                    }
                }
            }
            UText {
                objectName: "packageSummary"
                x: Theme.pad
                width: parent.width - 2 * Theme.pad
                visible: text !== ""
                text: view.software.summary
            }
            Column {
                x: Theme.pad
                width: parent.width - 2 * Theme.pad
                spacing: 6
                visible: view.software.working
                UText {
                    objectName: "packageLine"
                    width: parent.width
                    text: view.software.line
                }
                UBar {
                    width: parent.width
                    visible: view.software.progress >= 0
                    value: view.software.progress
                    name: view.software.name
                }
            }
            Flow {
                x: Theme.pad
                width: parent.width - 2 * Theme.pad
                spacing: 8
                visible: !view.software.working
                UButton {
                    objectName: "get"
                    kind: "main"
                    visible: text !== ""
                    text: view.software.mainText
                    enabled: view.software.canMain
                    why: view.software.why
                    onClicked: view.software.act()
                }
                UButton {
                    objectName: "removePackage"
                    visible: view.software.canRemove
                    text: qsTr("Remove…")
                    onClicked: view.software.begin(SoftwareDesk.Remove)
                }
                UButton {
                    objectName: "website"
                    visible: view.software.homepage !== ""
                    kind: "quiet"
                    text: qsTr("Website")
                    Accessible.name: qsTr("Open %1").arg(view.software.homepage)
                    onClicked: view.software.openHomepage()
                }
            }
            UText {
                objectName: "packageWhy"
                x: Theme.pad
                width: parent.width - 2 * Theme.pad
                visible: text !== ""
                text: view.software.why
                color: Theme.muted
            }
            UText {
                objectName: "removeWhy"
                x: Theme.pad
                width: parent.width - 2 * Theme.pad
                visible: text !== ""
                text: view.software.removeWhy
                color: Theme.muted
            }
            UNotes {
                objectName: "packageDescription"
                x: Theme.pad
                width: Math.min(parent.width - 2 * Theme.pad, 620)
                visible: view.software.description !== ""
                markdown: view.software.description
                Accessible.name: qsTr("Description")
            }
            Column {
                width: parent.width
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Repeater {
                    model: view.software.facts
                    UFact {
                        required property var modelData
                        width: column.width
                        name: modelData.label
                        value: modelData.value
                    }
                }
            }
        }
    }
}
