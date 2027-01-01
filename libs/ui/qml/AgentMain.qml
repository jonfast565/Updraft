pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

T.ApplicationWindow {
    id: win
    required property AgentDesk desk
    signal quitAsked
    // In the list that is open; this computer's page has none, so it looks for software there.
    function find(): void {
        if (desk.place === AgentDesk.Updates) {
            updatesList.find();
        } else if (desk.place === AgentDesk.History) {
            historyList.find();
        } else if (desk.place === AgentDesk.Programs) {
            programs.find();
        } else if (desk.place === AgentDesk.Settings) {
            settings.find();
        } else if (desk.software.offered || desk.place === AgentDesk.Software) {
            desk.place = AgentDesk.Software;
            software.find();
        }
    }
    title: qsTr("Updraft")
    width: 820
    height: 520
    minimumWidth: 640
    minimumHeight: 380
    color: Theme.page
    font.pixelSize: Theme.body
    menuBar: Qt.platform.os === "osx" ? bar.createObject(win) as T.MenuBar : null

    Component {
        id: bar
        AgentMenus {
            desk: win.desk
            onQuitAsked: win.quitAsked()
            onColorsAsked: colors.open()
            onFindAsked: win.find()
        }
    }
    Shortcut {
        sequences: [StandardKey.Refresh]
        onActivated: win.desk.check()
    }
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    Shortcut {
        sequences: [StandardKey.Quit]
        enabled: Qt.platform.os !== "osx"
        onActivated: win.quitAsked()
    }
    Shortcut {
        sequence: "Ctrl+1"
        onActivated: win.desk.place = AgentDesk.Updates
    }
    Shortcut {
        sequence: "Ctrl+2"
        onActivated: win.desk.place = AgentDesk.Software
    }
    Shortcut {
        sequence: "Ctrl+3"
        onActivated: win.desk.place = AgentDesk.History
    }
    Shortcut {
        sequence: "Ctrl+4"
        onActivated: win.desk.place = AgentDesk.Computer
    }
    Shortcut {
        sequence: "Ctrl+5"
        onActivated: win.desk.place = AgentDesk.Programs
    }
    Shortcut {
        sequence: "Ctrl+6"
        onActivated: win.desk.place = AgentDesk.Files
    }
    Shortcut {
        sequences: [StandardKey.Preferences, "Ctrl+7"]
        onActivated: win.desk.place = AgentDesk.Settings
    }
    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: win.find()
    }
    UHelpKey {
        onAsked: HelpDoor.open(win.desk.helpPage())
    }

    Workspace {
        id: space
        anchors.fill: parent
        listShown: win.desk.place === AgentDesk.Updates || win.desk.place === AgentDesk.History
        sidebar: AgentSidebar {
            anchors.fill: parent
            desk: win.desk
            narrow: space.narrow
        }
        list: [
            UpdatesList {
                id: updatesList
                anchors.fill: parent
                visible: win.desk.place === AgentDesk.Updates
                desk: win.desk
            },
            HistoryList {
                id: historyList
                anchors.fill: parent
                visible: win.desk.place === AgentDesk.History
                history: win.desk.history
            }
        ]
        detail: [
            UBanner {
                id: message
                objectName: "message"
                width: parent.width
                text: win.desk.message
                tone: win.desk.messageTone
                onDismissed: win.desk.dismiss()
            },
            Item {
                anchors {
                    fill: parent
                    topMargin: message.visible ? message.height : 0
                }
                ProductDetail {
                    anchors.fill: parent
                    visible: win.desk.place === AgentDesk.Updates
                    desk: win.desk
                }
                SoftwareView {
                    id: software
                    anchors.fill: parent
                    visible: win.desk.place === AgentDesk.Software
                    desk: win.desk
                }
                ProgramsPage {
                    id: programs
                    anchors.fill: parent
                    visible: win.desk.place === AgentDesk.Programs
                    desk: win.desk.programs
                    off: win.desk.programsOff
                }
                FilesPage {
                    anchors.fill: parent
                    visible: win.desk.place === AgentDesk.Files
                    files: win.desk.files
                    off: win.desk.filesOff
                }
                SettingsPage {
                    id: settings
                    anchors.fill: parent
                    visible: win.desk.place === AgentDesk.Settings
                    desk: win.desk.settings
                    keep: win.desk.keepUpdated
                }
                HistoryDetail {
                    anchors.fill: parent
                    visible: win.desk.place === AgentDesk.History
                    history: win.desk.history
                }
                ComputerPage {
                    anchors.fill: parent
                    visible: win.desk.place === AgentDesk.Computer
                    desk: win.desk
                    onColorsAsked: colors.open()
                }
            }
        ]
    }
    UColors {
        id: colors
    }
    KeepUpdated {
        desk: win.desk.keepUpdated
    }
    HelpSheet {
        help: win.desk.help
    }
    RightsSheet {
        rights: win.desk.rights
    }
    Questions {
        page: win.desk.page
    }
}
