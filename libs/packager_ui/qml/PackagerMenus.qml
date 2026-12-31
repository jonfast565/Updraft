import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The menu bar of a Mac. Elsewhere the same is in the window.
T.MenuBar {
    id: menus
    required property PackagerDesk desk
    signal quitAsked
    signal colorsAsked
    T.Menu {
        title: qsTr("File")
        T.MenuItem {
            text: qsTr("Choose file…")
            enabled: !menus.desk.busy
            onTriggered: menus.desk.chooseFile()
        }
        T.MenuItem {
            text: qsTr("Choose folder…")
            enabled: !menus.desk.busy
            onTriggered: menus.desk.chooseFolder()
        }
        T.MenuItem {
            text: qsTr("Start over")
            enabled: menus.desk.stage === PackagerDesk.Filling
            onTriggered: menus.desk.startOver()
        }
        T.MenuItem {
            text: qsTr("Quit Updraft Packager")
            onTriggered: menus.quitAsked()
        }
    }
    T.Menu {
        title: qsTr("View")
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
            onTriggered: HelpDoor.open("packager")
        }
    }
}
