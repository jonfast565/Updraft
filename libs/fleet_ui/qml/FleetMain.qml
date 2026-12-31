pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Packager
import Updraft.Fleet.Catalog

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
    readonly property bool onMachines: desk.place === ConsoleDesk.Machines
    readonly property bool onTable: onMachines && desk.machinesView === ConsoleDesk.AllMachines
    readonly property bool onJoining: onMachines && desk.configured && desk.machinesView === ConsoleDesk.JoiningMachines
    readonly property bool onMachineSettings: onMachines && desk.configured && desk.machinesView === ConsoleDesk.SettingsOfMachines
    readonly property bool unseen: desk.configured && desk.machines.total === 0 && (desk.machines.state === MachinesDesk.Loading || desk.machines.state === MachinesDesk.Failed)   // not the same as an empty fleet
    readonly property bool onRollouts: desk.place === ConsoleDesk.Rollouts
    readonly property bool onSoftware: desk.place === ConsoleDesk.Software
    readonly property bool onScripts: desk.place === ConsoleDesk.Scripts
    readonly property bool onCompliance: desk.place === ConsoleDesk.Compliance
    readonly property bool onAccounts: desk.place === ConsoleDesk.Accounts
    readonly property bool onKeys: desk.place === ConsoleDesk.Keys
    readonly property bool onSettings: desk.place === ConsoleDesk.Settings
    readonly property bool shelves: onSoftware && desk.configured && !desk.adding && (desk.software.view === SoftwareDesk.Catalogue || desk.software.view === SoftwareDesk.Installed)   // it takes the room
    function find(): void {
        if (win.shelves || win.onSoftware && desk.configured && !desk.adding && desk.software.view === SoftwareDesk.Assigned) {
            return software.find();
        }
        if (win.onJoining) {
            return joining.find();
        }
        if (win.onMachineSettings) {
            return machineSettings.find();
        }
        if (win.onRollouts && desk.configured && rollouts.find() || win.onScripts && desk.configured && scripts.find() || win.onCompliance && desk.configured && rules.find()) {
            return;
        }
        if (win.onKeys && keys.find()) {
            return;
        }
        if (win.onAccounts && desk.configured && accounts.find() || desk.place === ConsoleDesk.Activity && activity.find()) {
            return;
        }
        desk.place = ConsoleDesk.Machines;   // a page with nothing to search
        desk.machinesView = ConsoleDesk.AllMachines;
        table.find();
    }

    Shortcut {
        sequences: [StandardKey.Refresh]
        onActivated: win.desk.refresh()
    }
    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: win.find()
    }
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    UHelpKey {
        onAsked: HelpDoor.open(win.desk.helpPage())
    }
    Shortcut {
        sequences: [StandardKey.Quit]
        onActivated: win.quitAsked()
    }
    Instantiator {
        model: 9
        Shortcut {
            required property int index
            sequence: "Ctrl+" + (index + 1)
            onActivated: win.desk.place = index
        }
    }

    Workspace {
        id: space
        anchors.fill: parent
        narrowBelow: 960
        listShown: win.onMachines ? win.desk.machines.total > 0 || win.desk.configured : win.onSettings || win.onKeys || win.onSoftware || (win.onRollouts || win.onScripts || win.onCompliance || win.onAccounts) && win.desk.configured
        listFills: win.onTable || !win.desk.configured && win.onMachines || win.shelves
        detailShown: win.shelves ? win.desk.software.detail : !win.onMachines || !listShown || win.onJoining || win.onMachineSettings || win.desk.machines.chosen > 0
        sidebar: FleetSidebar {
            anchors.fill: parent
            desk: win.desk
            narrow: space.narrow
        }
        list: [
            MachinesViews {
                z: 1
                y: Theme.header
                width: parent?.width ?? 0
                visible: win.onMachines && win.desk.configured
                desk: win.desk
            },
            MachinesTable {
                id: table
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onMachines && !win.onJoining && !win.onMachineSettings
                switchRoom: win.desk.configured ? Theme.control + 6 : 0
                some: win.desk.machines.total > 0
                desk: win.desk.machines
                onMenuAsked: (from, x, y) => actions.popup(from, x, y)
            },
            FleetState {
                anchors {
                    fill: parent
                    topMargin: Theme.header + Theme.control
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: table.visible && !table.some
                desk: win.desk
            },
            JoiningList {
                id: joining
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onJoining
                desk: win.desk.joining
            },
            SettingPlaces {
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onMachineSettings
                desk: win.desk.machineSettings
            },
            RolloutList {
                id: rollouts
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onRollouts
                desk: win.desk.rollouts
            },
            SoftwareList {
                id: software
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onSoftware
                desk: win.desk.software
                configured: win.desk.configured
                adding: win.desk.adding
                onAddAsked: on => win.desk.adding = on
                onIdeAsked: win.desk.openIde()
            },
            SettingsList {
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onSettings
                desk: win.desk.settings
            },
            RuleList {
                id: rules
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onCompliance
                desk: win.desk.compliance
            },
            ScriptsList {
                id: scripts
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onScripts
                desk: win.desk.scripts
            },
            AccountsList {
                id: accounts
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onAccounts
                desk: win.desk.accounts
            },
            KeysList {
                id: keys
                anchors {
                    fill: parent
                    bottomMargin: message.visible ? message.height : 0
                }
                visible: win.onKeys
                desk: win.desk.keys
            }
        ]
        detail: Item {
            anchors {
                fill: parent
                bottomMargin: message.visible ? message.height : 0
            }
            OverviewPane {
                anchors.fill: parent
                visible: win.desk.place === ConsoleDesk.Overview && win.desk.configured && !win.unseen
                desk: win.desk
            }
            MachinePane {
                anchors.fill: parent
                visible: win.onMachines && space.listShown && !win.onJoining && !win.onMachineSettings
                desk: win.desk.machines
                onMenuAsked: (from, x, y) => actions.popup(from, x, y)
                onPastScriptsAsked: win.desk.showPastScripts()
                onSettingsAsked: win.desk.openMachineSettings()
            }
            JoiningPane {
                anchors.fill: parent
                visible: win.onJoining
                desk: win.desk.joining
            }
            MachineSettingsPane {
                id: machineSettings
                anchors.fill: parent
                visible: win.onMachineSettings
                desk: win.desk.machineSettings
            }
            StagedPane {
                anchors.fill: parent
                visible: win.onRollouts && space.listShown && win.desk.rollouts.view === RolloutsDesk.Staged
                desk: win.desk.rollouts.staged
            }
            CommandPane {
                anchors.fill: parent
                visible: win.onRollouts && space.listShown && win.desk.rollouts.view === RolloutsDesk.Commands
                desk: win.desk.rollouts.commands
            }
            SchedulePane {
                anchors.fill: parent
                visible: win.onRollouts && space.listShown && win.desk.rollouts.view === RolloutsDesk.Schedules
                desk: win.desk.rollouts.schedules
            }
            WaitingPane {
                anchors.fill: parent
                visible: win.onRollouts && space.listShown && win.desk.rollouts.view === RolloutsDesk.Waiting
                desk: win.desk.rollouts.commands
            }
            ScriptsPane {
                anchors.fill: parent
                visible: win.onScripts && space.listShown
                desk: win.desk.scripts
            }
            ActivityPane {
                id: activity
                anchors.fill: parent
                visible: win.desk.place === ConsoleDesk.Activity
                desk: win.desk.activity
            }
            SettingsPane {
                anchors.fill: parent
                visible: win.onSettings
                desk: win.desk
                onColorsAsked: colors.open()
            }
            RulePane {
                anchors.fill: parent
                visible: win.onCompliance && space.listShown
                desk: win.desk.compliance
            }
            AccountPane {
                anchors.fill: parent
                visible: win.onAccounts && space.listShown
                desk: win.desk.accounts
                onLinkAsked: accountSheets.link()
            }
            KeysPane {
                anchors.fill: parent
                visible: win.onKeys
                desk: win.desk.keys
            }
            CatalogPane {
                anchors.fill: parent
                visible: win.shelves && win.desk.software.view === SoftwareDesk.Catalogue
                desk: win.desk.software.catalog
                assigning: win.desk.software.assigned
            }
            SortingPane {
                anchors.fill: parent
                visible: win.onSoftware && win.desk.configured && !win.desk.adding && win.desk.software.view === SoftwareDesk.Categories
                desk: win.desk.software.sorting
            }
            AssignPane {
                anchors.fill: parent
                visible: win.onSoftware && win.desk.configured && !win.desk.adding && win.desk.software.view === SoftwareDesk.Assigned
                desk: win.desk.software.assigned
            }
            SoftwarePane {
                anchors.fill: parent
                visible: win.shelves && win.desk.software.view === SoftwareDesk.Installed
                desk: win.desk.software
            }
            Item {
                anchors.fill: parent
                visible: win.desk.adding
                UText {
                    objectName: "addTitle"
                    x: Theme.pad
                    height: Theme.header
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Add software")
                    font.pixelSize: Theme.title
                    font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                UIconButton {
                    objectName: "addClose"
                    anchors {
                        right: parent.right
                        rightMargin: 6
                    }
                    y: (Theme.header - height) / 2
                    glyph: UIcon.Cancel
                    text: qsTr("Close")
                    onClicked: win.desk.adding = false
                }
                Rectangle {
                    y: Theme.header
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                PackagerPane {
                    anchors {
                        fill: parent
                        topMargin: Theme.header + 1
                    }
                    desk: win.desk.packager
                }
            }
            FleetState {
                anchors.fill: parent
                visible: !win.desk.adding && (!space.listShown || win.onSoftware && !win.desk.configured) && (win.onMachines || win.desk.place === ConsoleDesk.Overview && win.unseen || !win.desk.configured && win.desk.place !== ConsoleDesk.Activity)
                desk: win.desk
            }
        }
    }
    UBanner {
        id: message
        objectName: "message"
        x: space.width - space.room
        anchors.bottom: parent.bottom                   // what is above it stays where it is
        width: parent.width - x
        text: win.desk.message
        tone: win.desk.messageTone
        action: win.desk.messageAction
        onTriggered: win.desk.actOnMessage()
        onDismissed: win.desk.dismiss()
    }
    MachineActions {
        id: actions
        desk: win.desk.machines
        onSettingsAsked: win.desk.openMachineSettings()
        onPastScriptsAsked: win.desk.showPastScripts()
        onResultsAsked: shared.ask()
    }
    SharedResults {
        id: shared
        desk: win.desk
    }
    MachineSheets {
        desk: win.desk.machines
    }
    JoiningSheets {
        desk: win.desk.joining
        onKeysAsked: key => win.desk.openKey(key)
    }
    SettingSheets {
        desk: win.desk.machineSettings
    }
    SendSheet {
        desk: win.desk.sending
    }
    PlanSheet {
        form: win.desk.plan
    }
    ReviewSheet {
        desk: win.desk.rollouts.review
    }
    RuleSheet {
        form: win.desk.compliance.form
    }
    ExceptionSheet {
        form: win.desk.compliance.exception
    }
    FilesSheet {
        desk: win.desk.files
    }
    PackageSheet {
        form: win.desk.software.catalog.form
    }
    SortingSheet {
        form: win.desk.software.sorting.form
    }
    AssignSheet {
        form: win.desk.software.assigned.form
    }
    AccountSheets {
        id: accountSheets
        desk: win.desk.accounts
    }
    KeySheets {
        desk: win.desk.keys
    }
    MyAccountSheet {
        desk: win.desk.me
        onKeysAsked: win.desk.openKey("programs")
    }
    AccessKeysSheet {
        desk: win.desk.accessKeys
    }
    RunSheet {
        desk: win.desk.review
        here: !win.desk.inEditor
    }
    SureSheet {
        desk: win.desk.sure
        here: !win.desk.inEditor
    }
    ConfirmSheet {
        desk: win.desk.confirm
        here: !win.desk.inEditor
    }
    ApproveSheet {
        desk: win.desk.approving
        here: !win.desk.inEditor
    }
    UColors {
        id: colors
    }
    SignInSheet {
        model: win.desk.signIn
        onNewFleetAsked: win.desk.newFleet.begin()
        onServersAsked: win.desk.servers.begin()
    }
    ServersSheet {
        desk: win.desk.servers
    }
    NewFleetSheet {
        desk: win.desk.newFleet
    }
}
