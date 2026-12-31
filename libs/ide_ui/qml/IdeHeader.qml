pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Where the script is, and what is done with it. Its name is on its tab.
Item {
    id: head
    required property IdeTabs docs
    required property IdeDesk desk
    readonly property bool writing: desk.place === IdeDesk.Script
    signal findAsked(bool replace)
    signal lineAsked
    signal commentAsked
    signal completeAsked
    signal colorsAsked
    height: Theme.header
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    UText {
        objectName: "folder"
        anchors {
            left: parent.left
            leftMargin: Theme.pad
            right: actions.left
            rightMargin: 12
            verticalCenter: parent.verticalCenter
        }
        text: head.desk.folder
        color: Theme.muted
        font.pixelSize: Theme.small
        elide: Text.ElideMiddle
        wrapMode: Text.NoWrap
    }
    Row {
        id: actions
        anchors {
            right: parent.right
            rightMargin: Theme.pad
            verticalCenter: parent.verticalCenter
        }
        spacing: 6
        UButton {
            id: opener
            objectName: "open"
            text: head.docs.recent.length > 0 ? qsTr("Open") : qsTr("Open…")
            menu: head.docs.recent.length > 0
            onClicked: menu ? files.popup(opener, 0, opener.height + 4) : head.docs.chooseFile()
            UMenu {
                id: files
                UMenuItem {
                    objectName: "chooseFile"
                    text: qsTr("Open…")
                    onTriggered: head.docs.chooseFile()
                }
                Instantiator {
                    model: head.docs.recent
                    onObjectAdded: (index, object) => files.insertItem(index + 1, object as T.MenuItem)
                    onObjectRemoved: (index, object) => files.removeItem(object as T.MenuItem)
                    UMenuItem {
                        required property string modelData
                        text: modelData.split(/[\/\\]/).slice(-2).join("/")
                        onTriggered: head.docs.open(modelData)
                    }
                }
            }
        }
        UButton {
            objectName: "save"
            text: head.desk.path === "" ? qsTr("Save…") : qsTr("Save")
            onClicked: head.desk.save()
        }
        UButton {
            objectName: "preview"
            text: qsTr("Preview")
            Accessible.description: qsTr("Walk through the wizard. Nothing is installed.")
            onClicked: head.desk.preview()
        }
        UButton {
            objectName: "build"
            kind: "main"
            text: qsTr("Build…")
            enabled: !head.desk.building
            why: qsTr("A package is being built")
            onClicked: head.desk.askBuild()
        }
        UIconButton {
            id: more
            objectName: "more"
            text: qsTr("More")
            glyph: UIcon.More
            Accessible.role: Accessible.ButtonMenu
            onClicked: rest.popup(more, more.width - rest.width, more.height + 4)
            UMenu {
                id: rest
                UMenuItem {
                    objectName: "new"
                    text: qsTr("New")
                    onTriggered: head.docs.startNew()
                }
                UMenuItem {
                    text: qsTr("Save as…")
                    onTriggered: head.desk.saveAs()
                }
                UMenuItem {
                    text: qsTr("Undo")
                    onTriggered: head.desk.undo()
                }
                UMenuItem {
                    text: qsTr("Redo")
                    onTriggered: head.desk.redo()
                }
                UMenuItem {
                    text: qsTr("Find…")
                    onTriggered: head.findAsked(false)
                }
                UMenuItem {
                    text: qsTr("Replace…")
                    onTriggered: head.findAsked(true)
                }
                UMenuItem {
                    objectName: "goToLine"
                    text: qsTr("Go to line…")
                    onTriggered: head.lineAsked()
                }
                UMenuItem {
                    text: qsTr("Comment or uncomment")
                    enabled: head.writing
                    why: qsTr("Only in the script")
                    onTriggered: head.commentAsked()
                }
                UMenuItem {
                    text: qsTr("Complete word")
                    enabled: head.writing
                    why: qsTr("Only in the script")
                    onTriggered: head.completeAsked()
                }
                UMenuItem {
                    text: qsTr("Colors…")
                    onTriggered: head.colorsAsked()
                }
                UMenuItem {
                    objectName: "ideHelp"
                    text: qsTr("Updraft Help")
                    enabled: HelpDoor.there
                    onTriggered: HelpDoor.open("ide")
                }
            }
        }
    }
}
