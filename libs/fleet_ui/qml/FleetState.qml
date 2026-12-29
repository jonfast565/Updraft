import QtQuick
import Updraft.Style

// Instead of a page that has nothing to show: why, and what to do.
UEmpty {
    id: state
    required property ConsoleDesk desk
    readonly property int now: desk.machines.state
    objectName: "state"
    glyph: now === MachinesDesk.Failed ? UIcon.Alert : UIcon.Computer
    title: now === MachinesDesk.SignedOut ? qsTr("Not signed in") : now === MachinesDesk.Failed ? qsTr("The server can’t be reached") : now === MachinesDesk.Loading ? qsTr("Loading") : qsTr("No machines yet")
    text: now === MachinesDesk.SignedOut ? desk.signInWords : now === MachinesDesk.Failed ? desk.machines.problem : now === MachinesDesk.Loading ? "" : qsTr("A machine shows up here with its first report.")
    action: now === MachinesDesk.SignedOut ? qsTr("Sign in…") : now === MachinesDesk.Failed ? qsTr("Try again") : now === MachinesDesk.Empty && desk.joining.whyNotCode === "" ? qsTr("Add a machine…") : ""
    second: now === MachinesDesk.SignedOut && !desk.signIn.hereRuns ? qsTr("Set up a fleet…") : ""
    onSecondTriggered: desk.newFleet.begin()
    onTriggered: now === MachinesDesk.SignedOut ? desk.askToSignIn() : now === MachinesDesk.Failed ? desk.refresh() : desk.addMachine()
}
