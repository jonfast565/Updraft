import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The menu bar of a Mac. Elsewhere the same is in the window.
T.MenuBar {
    id: menus
    required property AgentDesk desk
    signal quitAsked
    signal colorsAsked
    signal findAsked
    T.Menu {
        title: qsTr("Updates")
        T.MenuItem {
            text: menus.desk.checking ? qsTr("Checking for updates") : qsTr("Check for updates")
            enabled: menus.desk.canCheck
            onTriggered: menus.desk.check()
        }
        T.MenuItem {
            text: menus.desk.paused ? qsTr("Resume updates") : qsTr("Pause updates")
            enabled: menus.desk.online
            onTriggered: menus.desk.togglePause()
        }
        T.MenuItem {
            text: qsTr("Quit Updraft")
            onTriggered: menus.quitAsked()
        }
    }
    T.Menu {
        title: qsTr("View")
        T.MenuItem {
            text: qsTr("Updates")
            onTriggered: menus.desk.place = AgentDesk.Updates
        }
        T.MenuItem {
            text: qsTr("Get software")
            onTriggered: menus.desk.place = AgentDesk.Software
        }
        T.MenuItem {
            text: qsTr("History")
            onTriggered: menus.desk.place = AgentDesk.History
        }
        T.MenuItem {
            text: qsTr("This computer")
            onTriggered: menus.desk.place = AgentDesk.Computer
        }
        T.MenuItem {
            text: qsTr("Programs")
            onTriggered: menus.desk.place = AgentDesk.Programs
        }
        T.MenuItem {
            text: qsTr("Files")
            onTriggered: menus.desk.place = AgentDesk.Files
        }
        T.MenuItem {
            text: qsTr("Settings")
            onTriggered: menus.desk.place = AgentDesk.Settings
        }
        T.MenuItem {
            text: qsTr("Ask for help…")
            enabled: menus.desk.help.offered && menus.desk.help.whyNot === ""
            onTriggered: menus.desk.help.begin()
        }
        T.MenuItem {
            text: qsTr("Find")
            onTriggered: menus.findAsked()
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
            onTriggered: HelpDoor.open(menus.desk.helpPage())
        }
    }
}
