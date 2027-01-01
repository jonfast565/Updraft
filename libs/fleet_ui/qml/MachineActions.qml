import QtQuick
import Updraft.Style

// What can be done with the machines chosen: the ⋯ of their pane, and a right click.
UMenu {
    id: menu
    required property MachinesDesk desk
    readonly property bool one: desk.chosen === 1
    signal pastScriptsAsked
    signal resultsAsked
    signal settingsAsked
    objectName: "actions"
    UMenuItem {
        objectName: "menuSend"
        text: qsTr("Send…")
        enabled: menu.desk.whyNot === ""
        why: menu.desk.whyNot
        onTriggered: menu.desk.send()
    }
    UMenuItem {
        objectName: "menuScript"
        text: qsTr("Run script…")
        enabled: menu.desk.whyNot === ""
        why: menu.desk.whyNot
        onTriggered: menu.desk.runScript()
    }
    UMenuItem {
        objectName: "menuPastScripts"
        text: qsTr("Past scripts")
        onTriggered: menu.pastScriptsAsked()
    }
    UMenuItem {
        objectName: "menuResults"
        text: qsTr("Results…")
        onTriggered: menu.resultsAsked()
    }
    UMenuItem {
        objectName: "menuTerminal"
        text: menu.one ? qsTr("Terminal…") : qsTr("Terminal on %1 machines…").arg(menu.desk.chosen)
        enabled: menu.desk.whyNotTerminal === ""
        why: menu.desk.whyNotTerminal
        onTriggered: menu.desk.terminal()
    }
    UMenuItem {
        objectName: "menuManage"
        text: menu.one ? qsTr("Services and logs…") : qsTr("Services and logs on %1 machines…").arg(menu.desk.chosen)
        enabled: menu.desk.whyNotManage === ""
        why: menu.desk.whyNotManage
        onTriggered: menu.desk.manage()
    }
    UMenuItem {
        objectName: "menuFiles"
        text: menu.one ? qsTr("Files…") : qsTr("Files on %1 machines…").arg(menu.desk.chosen)
        enabled: menu.desk.whyNotFiles === ""
        why: menu.desk.whyNotFiles
        onTriggered: menu.desk.files()
    }
    UMenuItem {
        objectName: "menuDesktop"
        text: menu.one ? qsTr("Desktop…") : qsTr("Desktop on %1 machines…").arg(menu.desk.chosen)
        enabled: menu.desk.whyNotDesktop === ""
        why: menu.desk.whyNotDesktop
        onTriggered: menu.desk.desktop()
    }
    UMenuItem {
        objectName: "menuWake"
        text: menu.desk.wakeText
        enabled: menu.desk.whyNot === "" && menu.desk.asleep > 0
        why: menu.desk.whyNot !== "" ? menu.desk.whyNot : qsTr("Online already.")
        onTriggered: menu.desk.wake()
    }
    UMenuItem {
        objectName: "menuTags"
        text: menu.one ? qsTr("Tags and note…") : qsTr("Tags…")
        enabled: menu.desk.whyNot === ""
        why: menu.desk.whyNot
        onTriggered: menu.desk.editAbout()
    }
    UMenuItem {
        objectName: "menuSettings"
        text: qsTr("Settings")
        onTriggered: menu.settingsAsked()
    }
    UMenuItem {
        objectName: "menuForget"
        text: qsTr("Forget…")
        enabled: menu.desk.whyNotForget === ""
        why: menu.desk.whyNotForget
        onTriggered: menu.desk.askToForget()
    }
}
