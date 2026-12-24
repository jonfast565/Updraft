pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

T.ApplicationWindow {
    id: win
    required property ConsoleDesk desk
    signal quitAsked
    title: qsTr("Updraft Fleet")
    width: 1180
    height: 720
    minimumWidth: 800
    minimumHeight: 480
    color: Theme.page
    font.pixelSize: Theme.body
    menuBar: Qt.platform.os === "osx" ? bar.createObject(win) as T.MenuBar : null
    readonly property bool onMachines: desk.place === ConsoleDesk.Machines
    readonly property bool onRollouts: desk.place === ConsoleDesk.Rollouts
    readonly property bool onScripts: desk.place === ConsoleDesk.Scripts
    readonly property bool ported: onScripts || desk.place === ConsoleDesk.Overview || onMachines || onRollouts || desk.place === ConsoleDesk.Activity
    function find(): void {
        desk.place = ConsoleDesk.Machines;
        table.find();
    }

    Component { id: bar; FleetMenus { desk: win.desk; onQuitAsked: win.quitAsked(); onFindAsked: win.find(); onColorsAsked: colors.open() } }
    Shortcut { sequences: [StandardKey.Refresh]; onActivated: win.desk.refresh() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: win.find() }
    Shortcut { sequences: [StandardKey.Close]; onActivated: win.close() }
    Shortcut { sequences: [StandardKey.Quit]; enabled: Qt.platform.os !== "osx"; onActivated: win.quitAsked() }
    Instantiator {
        model: 9
        Shortcut { required property int index; sequence: "Ctrl+" + (index + 1); onActivated: win.desk.place = index }
    }

    Workspace {
        id: space
        anchors.fill: parent
        narrowBelow: 960
        listShown: win.onMachines && win.desk.machines.total > 0 || (win.onRollouts || win.onScripts) && win.desk.configured
        listFills: win.onMachines
        detailShown: !win.onMachines || !listShown || win.desk.machines.chosen > 0
        sidebar: FleetSidebar { anchors.fill: parent; desk: win.desk; narrow: space.narrow }
        list: [
            MachinesTable {
                id: table
                anchors { fill: parent; topMargin: message.visible && !space.detailShown ? message.height : 0 }
                visible: win.onMachines
                desk: win.desk.machines
                onMenuAsked: (from, x, y) => actions.popup(from, x, y)
            },
            RolloutList { anchors { fill: parent; topMargin: message.visible ? message.height : 0 } visible: win.onRollouts; desk: win.desk.rollouts },
            ScriptsList { anchors { fill: parent; topMargin: message.visible ? message.height : 0 } visible: win.onScripts; desk: win.desk.scripts }
        ]
        detail: Item {
            anchors { fill: parent; topMargin: message.visible ? message.height : 0 }
            OverviewPane { anchors.fill: parent; visible: win.desk.place === ConsoleDesk.Overview && win.desk.configured; desk: win.desk }
            MachinePane {
                anchors.fill: parent
                visible: win.onMachines && space.listShown
                desk: win.desk.machines
                onMenuAsked: (from, x, y) => actions.popup(from, x, y)
            }
            StagedPane { anchors.fill: parent; visible: win.onRollouts && space.listShown && win.desk.rollouts.view === RolloutsDesk.Staged; desk: win.desk.rollouts.staged }
            CommandPane { anchors.fill: parent; visible: win.onRollouts && space.listShown && win.desk.rollouts.view === RolloutsDesk.Commands; desk: win.desk.rollouts.commands }
            WaitingPane { anchors.fill: parent; visible: win.onRollouts && space.listShown && win.desk.rollouts.view === RolloutsDesk.Waiting; desk: win.desk.rollouts.commands }
            ScriptsPane { anchors.fill: parent; visible: win.onScripts && space.listShown; desk: win.desk.scripts }
            ActivityPane { anchors.fill: parent; visible: win.desk.place === ConsoleDesk.Activity; desk: win.desk.activity }
            FleetState { anchors.fill: parent; visible: win.ported && !space.listShown && (win.onMachines || !win.desk.configured && win.desk.place !== ConsoleDesk.Activity); desk: win.desk }
            UEmpty {
                anchors.fill: parent
                visible: !win.ported
                glyph: UIcon.Window
                objectName: "elsewhere"
                action: win.desk.place === ConsoleDesk.Settings ? qsTr("Colors…") : ""
                onTriggered: colors.open()
                title: qsTr("Still in the old window")
                text: qsTr("Start the console without --quick for this page.")
            }
        }
    }
    UBanner {
        id: message
        objectName: "message"
        x: space.narrow ? 44 : 164
        width: parent.width - x
        text: win.desk.message
        tone: win.desk.messageTone
        action: win.desk.messageAction
        onTriggered: win.desk.askToSignIn()
        onDismissed: win.desk.dismiss()
    }
    MachineActions { id: actions; desk: win.desk.machines; onPastScriptsAsked: win.desk.showPastScripts(); onResultsAsked: shared.ask() }
    SharedResults { id: shared; desk: win.desk }
    MachineSheets { desk: win.desk.machines }
    SendSheet { desk: win.desk.sending }
    PlanSheet { form: win.desk.plan }
    ReviewSheet { desk: win.desk.rollouts.review }
    FilesSheet { desk: win.desk.files }
    RunSheet { desk: win.desk.review; here: !win.desk.inEditor }
    SureSheet { desk: win.desk.sure; here: !win.desk.inEditor }
    SignSheet { desk: win.desk.signing; here: !win.desk.inEditor }
    UColors { id: colors }
    SignInSheet { model: win.desk.signIn }
}
