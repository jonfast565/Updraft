pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Code

// One open script: the text, who to run it on, and what came of it.
FocusScope {
    id: view
    required property ScriptEditorDesk desk
    required property string title                     // of its tab
    required property EditorActions acts
    readonly property alias pad: script
    readonly property alias search: finder
    function askLine(): void {
        sheets.askLine();
    }
    Component.onCompleted: desk.source.attach(script.script)

    EditorTargets {
        id: side
        anchors {
            right: parent.right
            top: parent.top
            bottom: parent.bottom
        }
        width: sideEdge.size
        desk: view.desk
    }
    UGrip {
        id: sideEdge
        objectName: "targetsEdge"
        after: true
        keptAs: "editor-targets"
        about: qsTr("Width of the machines to run it on")
        at: side.x
        standard: 372
        least: 320
        most: Math.max(standard, view.width - 360)
    }
    Item {
        id: work
        anchors {
            left: parent.left
            right: side.left
            top: parent.top
            bottom: parent.bottom
        }
        FocusScope {
            focus: true
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                bottom: below.top
                bottomMargin: 4
            }
            EditorBar {
                id: over
                width: parent.width
                desk: view.desk
                acts: view.acts
            }
            ToneNote {
                id: origin
                objectName: "editorOrigin"
                anchors {
                    left: parent.left
                    right: parent.right
                    top: over.bottom
                    margins: visible ? 6 : 0
                    leftMargin: Theme.pad
                    rightMargin: Theme.pad
                }
                text: view.desk.source.origin
                tone: 2
            }
            ScriptPad {
                id: script
                focus: true
                anchors {
                    left: parent.left
                    right: parent.right
                    top: origin.bottom
                    topMargin: origin.visible ? 6 : 0
                    bottom: finder.top
                }
            }
            FindBar {
                id: finder
                width: parent.width
                anchors.bottom: status.top
                pad: script
            }
            UToast {
                objectName: "editorSaid"
                anchors.topMargin: script.y + 8     // the toolbar stays free
                text: view.desk.said
                tone: view.desk.saidTone
                onDismissed: view.desk.dismiss()
            }
            Item {
                id: status
                width: parent.width
                height: 22
                anchors.bottom: parent.bottom
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                UText {
                    objectName: "position"
                    x: Theme.pad
                    anchors.verticalCenter: parent.verticalCenter
                    text: view.desk.source.position
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
                Row {
                    anchors {
                        right: parent.right
                        rightMargin: Theme.pad
                        verticalCenter: parent.verticalCenter
                    }
                    spacing: 4
                    UText {
                        objectName: "scriptSize"
                        anchors.verticalCenter: parent.verticalCenter
                        text: view.desk.size
                        color: Theme.tones[view.desk.sizeTone]
                        font.pixelSize: Theme.small
                        wrapMode: Text.NoWrap
                    }
                    UInfo {
                        height: 20
                        about: qsTr("the size")
                        words: qsTr("A script may have 48 KiB. With its arguments, checks and the machines you name, the whole command may have 64 KiB. If it is too large, choose a group in place of single machines, or have the script download the rest.")
                    }
                }
            }
        }
        Rectangle {
            anchors {
                bottom: below.top
                bottomMargin: 4
            }
            width: parent.width
            height: 1
            color: Theme.line
        }
        EditorBottom {
            id: below
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            height: edge.size
            desk: view.desk
        }
        UGrip {
            id: edge
            objectName: "editorBottomEdge"
            flat: true
            after: true
            keptAs: "editor-bottom"
            about: qsTr("Height of the results")
            at: below.y - 4
            standard: 270
            most: Math.max(least, work.height - 204)
        }
    }
    EditorSheets {
        id: sheets
        title: view.title
        desk: view.desk
        pad: script
    }
}
