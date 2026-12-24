pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

T.ApplicationWindow {
    id: win
    required property AgentDesk desk
    signal quitAsked
    title: qsTr("Updraft")
    width: 820
    height: 520
    minimumWidth: 640
    minimumHeight: 380
    color: Theme.page
    font.pixelSize: Theme.body
    menuBar: Qt.platform.os === "osx" ? bar.createObject(win) as T.MenuBar : null

    Component { id: bar; AgentMenus { desk: win.desk; onQuitAsked: win.quitAsked(); onColorsAsked: colors.open() } }
    Shortcut { sequences: [StandardKey.Refresh]; onActivated: win.desk.check() }
    Shortcut { sequences: [StandardKey.Close]; onActivated: win.close() }
    Shortcut { sequences: [StandardKey.Quit]; enabled: Qt.platform.os !== "osx"; onActivated: win.quitAsked() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.desk.place = AgentDesk.Updates }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.desk.place = AgentDesk.History }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.desk.place = AgentDesk.Computer }
    Shortcut { sequence: "Ctrl+4"; enabled: win.desk.software.offered; onActivated: win.desk.place = AgentDesk.Software }
    Shortcut { sequences: [StandardKey.Find]; enabled: win.desk.place === AgentDesk.Software; onActivated: software.find() }

    Workspace {
        id: space
        anchors.fill: parent
        listShown: win.desk.place === AgentDesk.Updates || win.desk.place === AgentDesk.History
        sidebar: AgentSidebar { anchors.fill: parent; desk: win.desk; narrow: space.narrow }
        list: [
            UpdatesList { anchors.fill: parent; visible: win.desk.place === AgentDesk.Updates; desk: win.desk },
            HistoryList { anchors.fill: parent; visible: win.desk.place === AgentDesk.History; history: win.desk.history }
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
                anchors { fill: parent; topMargin: message.visible ? message.height : 0 }
                ProductDetail { anchors.fill: parent; visible: win.desk.place === AgentDesk.Updates; desk: win.desk }
                SoftwareView { id: software; anchors.fill: parent; visible: win.desk.place === AgentDesk.Software; desk: win.desk }
                HistoryDetail { anchors.fill: parent; visible: win.desk.place === AgentDesk.History; history: win.desk.history }
                ComputerPage { anchors.fill: parent; visible: win.desk.place === AgentDesk.Computer; desk: win.desk; onColorsAsked: colors.open() }
            }
        ]
    }
    UColors { id: colors }
    Questions { page: win.desk.page }
}
