import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The menu bar of a Mac. Elsewhere the same is behind the header's last button.
T.MenuBar {
    id: menus
    required property IdeTabs docs
    readonly property IdeDesk desk: docs.desk
    readonly property bool writing: desk.place === IdeDesk.Script
    signal findAsked(bool replace)
    signal lineAsked
    signal commentAsked
    signal completeAsked
    signal colorsAsked
    signal nextAsked(bool forward)
    signal zoomAsked(int by)
    signal quitAsked
    T.Menu {
        title: qsTr("File")
        T.MenuItem {
            text: qsTr("New")
            onTriggered: menus.docs.startNew()
        }
        T.MenuItem {
            text: qsTr("Open…")
            onTriggered: menus.docs.chooseFile()
        }
        T.MenuItem {
            text: qsTr("Save")
            onTriggered: menus.desk.save()
        }
        T.MenuItem {
            text: qsTr("Save as…")
            onTriggered: menus.desk.saveAs()
        }
        T.MenuItem {
            text: qsTr("Close tab")
            onTriggered: menus.docs.close(menus.docs.current)
        }
        T.MenuItem {
            text: qsTr("Quit Updraft IDE")
            onTriggered: menus.quitAsked()
        }
    }
    T.Menu {
        title: qsTr("Edit")
        T.MenuItem {
            text: qsTr("Undo")
            onTriggered: menus.desk.undo()
        }
        T.MenuItem {
            text: qsTr("Redo")
            onTriggered: menus.desk.redo()
        }
        T.MenuItem {
            text: qsTr("Find…")
            onTriggered: menus.findAsked(false)
        }
        T.MenuItem {
            text: qsTr("Find next")
            onTriggered: menus.nextAsked(true)
        }
        T.MenuItem {
            text: qsTr("Find previous")
            onTriggered: menus.nextAsked(false)
        }
        T.MenuItem {
            text: qsTr("Replace…")
            onTriggered: menus.findAsked(true)
        }
        T.MenuItem {
            text: qsTr("Go to line…")
            onTriggered: menus.lineAsked()
        }
        T.MenuItem {
            text: qsTr("Comment or uncomment")
            enabled: menus.writing
            onTriggered: menus.commentAsked()
        }
        T.MenuItem {
            text: qsTr("Complete word")
            enabled: menus.writing
            onTriggered: menus.completeAsked()
        }
    }
    T.Menu {
        title: qsTr("Installer")
        T.MenuItem {
            text: qsTr("Preview")
            onTriggered: menus.desk.preview()
        }
        T.MenuItem {
            text: qsTr("Build…")
            enabled: !menus.desk.building
            onTriggered: menus.desk.askBuild()
        }
    }
    T.Menu {
        title: qsTr("View")
        T.MenuItem {
            text: qsTr("Script")
            onTriggered: menus.desk.showScript()
        }
        T.MenuItem {
            text: qsTr("Requirements")
            onTriggered: menus.desk.showNeeds()
        }
        T.MenuItem {
            text: qsTr("Zoom in")
            onTriggered: menus.zoomAsked(1)
        }
        T.MenuItem {
            text: qsTr("Zoom out")
            onTriggered: menus.zoomAsked(-1)
        }
        T.MenuItem {
            text: qsTr("Normal size")
            onTriggered: menus.zoomAsked(0)
        }
        T.MenuItem {
            text: qsTr("Colors…")
            onTriggered: menus.colorsAsked()
        }
    }
    T.Menu {
        title: qsTr("Help")
        T.MenuItem {
            text: qsTr("Updraft Help")
            enabled: HelpDoor.there
            onTriggered: HelpDoor.open("ide")
        }
    }
}
