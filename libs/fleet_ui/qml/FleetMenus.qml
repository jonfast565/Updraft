import QtQuick
import QtQuick.Templates as T

// The menu bar of a Mac. Elsewhere the same is in the window.
T.MenuBar {
    id: menus
    required property ConsoleDesk desk
    readonly property MachinesDesk machines: desk.machines
    readonly property bool some: machines.chosen > 0
    readonly property bool may: some && machines.whyNot === ""
    signal quitAsked
    signal findAsked
    signal colorsAsked
    T.Menu {
        title: qsTr("File")
        T.MenuItem { text: qsTr("Sign in…"); onTriggered: menus.desk.askToSignIn() }
        T.MenuItem { text: qsTr("My account…"); enabled: menus.desk.person; onTriggered: menus.desk.showAccount() }
        T.MenuItem { text: qsTr("Sign out"); enabled: menus.desk.configured; onTriggered: menus.desk.signOut() }
        T.MenuItem { text: qsTr("Quit Updraft Fleet"); onTriggered: menus.quitAsked() }
    }
    T.Menu {
        title: qsTr("View")
        T.MenuItem { text: qsTr("Overview"); onTriggered: menus.desk.place = ConsoleDesk.Overview }
        T.MenuItem { text: qsTr("Machines"); onTriggered: menus.desk.place = ConsoleDesk.Machines }
        T.MenuItem { text: qsTr("Software"); onTriggered: menus.desk.place = ConsoleDesk.Software }
        T.MenuItem { text: qsTr("Rollouts"); onTriggered: menus.desk.place = ConsoleDesk.Rollouts }
        T.MenuItem { text: qsTr("Compliance"); onTriggered: menus.desk.place = ConsoleDesk.Compliance }
        T.MenuItem { text: qsTr("Scripts"); onTriggered: menus.desk.place = ConsoleDesk.Scripts }
        T.MenuItem { text: qsTr("Settings"); onTriggered: menus.desk.place = ConsoleDesk.Settings }
        T.MenuItem { text: qsTr("Find a machine"); onTriggered: menus.findAsked() }
        T.MenuItem { text: qsTr("Refresh"); enabled: menus.desk.configured; onTriggered: menus.desk.refresh() }
        T.MenuItem { text: qsTr("Colors…"); onTriggered: menus.colorsAsked() }
    }
    T.Menu {
        title: qsTr("Fleet")
        T.MenuItem { text: qsTr("Send…"); enabled: menus.machines.whyNot === "" && menus.desk.configured; onTriggered: menus.desk.send() }
        T.MenuItem { text: qsTr("New script…"); enabled: menus.machines.whyNot === "" && menus.desk.configured; onTriggered: menus.desk.scripts.newScript() }
        T.MenuItem { text: qsTr("New staged rollout…"); enabled: menus.machines.whyNot === "" && menus.desk.configured; onTriggered: menus.desk.newRollout() }
        T.MenuItem { text: qsTr("Add software…"); onTriggered: menus.desk.adding = true }
        T.MenuItem { text: qsTr("Add rule…"); enabled: menus.machines.whyNot === "" && menus.desk.configured; onTriggered: { menus.desk.place = ConsoleDesk.Compliance; menus.desk.compliance.add(); } }
        T.MenuItem { text: qsTr("Script IDE"); onTriggered: menus.desk.openIde() }
    }
    T.Menu {
        title: qsTr("Machines")
        T.MenuItem { text: qsTr("Send…"); enabled: menus.may; onTriggered: menus.machines.send() }
        T.MenuItem { text: qsTr("Run script…"); enabled: menus.may; onTriggered: menus.machines.runScript() }
        T.MenuItem { text: qsTr("Tags…"); enabled: menus.may; onTriggered: menus.machines.editAbout() }
        T.MenuItem { text: qsTr("Forget…"); enabled: menus.some && menus.machines.whyNotForget === ""; onTriggered: menus.machines.askToForget() }
        T.MenuItem { text: qsTr("Export the list…"); enabled: menus.machines.list.count > 0; onTriggered: menus.machines.exportCsv() }
    }
}
