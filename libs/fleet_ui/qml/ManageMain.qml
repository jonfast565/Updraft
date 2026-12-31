pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// The services, the processes and the log of one machine.
T.ApplicationWindow {
    id: win
    required property ManageDesk desk
    title: qsTr("%1 - Services and logs").arg(desk.machineName)
    width: 980
    height: 660
    minimumWidth: 640
    minimumHeight: 460
    color: Theme.page
    font.pixelSize: Theme.body
    onClosing: close => close.accepted = sheets.mayClose()
    onVisibilityChanged: desk.watched = visibility !== Window.Minimized && visibility !== Window.Hidden
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    UHelpKey {
        where: "console.manage"
    }
    Shortcut {
        sequences: [StandardKey.Refresh]
        enabled: win.desk.live
        onActivated: win.desk.tab === ManageDesk.Log ? win.desk.log.search() : win.desk.refresh()
    }

    SessionStart {
        anchors.fill: parent
        visible: !win.desk.inSession
        desk: win.desk
        UChoice {
            objectName: "scope"
            part: "scope"
            name: qsTr("What to ask for")
            options: [qsTr("Only look"), qsTr("Look, start and stop")]
            current: win.desk.control ? 1 : 0
            onPicked: index => win.desk.control = index === 1
        }
    }
    Item {
        anchors.fill: parent
        visible: win.desk.inSession
        Item {
            id: bar
            width: parent.width
            height: Theme.header
            UChoice {
                objectName: "manageTabs"
                part: "manageTab"
                visible: win.desk.live
                x: Theme.pad - 8
                height: parent.height
                name: qsTr("What to show")
                options: [qsTr("Services"), qsTr("Processes"), qsTr("Log")]
                current: win.desk.tab
                onPicked: index => win.desk.tab = index
            }
            UText {
                visible: !win.desk.live
                x: Theme.pad
                anchors.verticalCenter: parent.verticalCenter
                text: win.desk.machineName
                font.weight: Font.DemiBold
                wrapMode: Text.NoWrap
            }
            Row {
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                spacing: 8
                UText {
                    objectName: "stats"
                    visible: text !== ""
                    height: Theme.control
                    verticalAlignment: Text.AlignVCenter
                    rightPadding: 8
                    text: win.desk.stats
                    color: Theme.muted
                    wrapMode: Text.NoWrap
                    Accessible.name: qsTr("Time left and round trip: %1").arg(text)
                }
                UButton {
                    objectName: "end"
                    text: win.desk.live ? qsTr("End…") : qsTr("Cancel")
                    Accessible.name: win.desk.live ? qsTr("End the session") : qsTr("Take back the request")
                    onClicked: win.desk.askToEnd()
                }
            }
        }
        SessionVerify {
            id: verify
            anchors.top: bar.bottom
            width: parent.width
            desk: win.desk
        }
        ToneNote {
            id: said
            objectName: "said"
            anchors {
                top: verify.bottom
                left: parent.left
                leftMargin: Theme.pad
                right: parent.right
                rightMargin: Theme.pad
            }
            height: visible ? implicitHeight + 8 : 0
            text: win.desk.said
            tone: win.desk.saidTone
        }
        Item {
            anchors {
                top: said.bottom
                bottom: foot.top
                left: parent.left
                right: parent.right
            }
            visible: win.desk.live
            ManageTable {
                objectName: "services"
                anchors.fill: parent
                visible: win.desk.tab === ManageDesk.Services
                list: win.desk.services
                about: qsTr("services")
                toned: 1
                onAsked: op => win.desk.act(op)
                UButton {
                    objectName: "logOf"
                    text: qsTr("Log")
                    Accessible.name: qsTr("Its lines in the log")
                    enabled: win.desk.services.chosen !== ""
                    why: qsTr("Choose a service first.")
                    onClicked: win.desk.showLogOf()
                }
            }
            ManageTable {
                objectName: "processes"
                anchors.fill: parent
                visible: win.desk.tab === ManageDesk.Processes
                list: win.desk.processes
                about: qsTr("processes")
                onAsked: op => win.desk.act(op)
            }
            ManageLogView {
                anchors.fill: parent
                visible: win.desk.tab === ManageDesk.Log
                log: win.desk.log
            }
        }
        UText {
            id: foot
            objectName: "hint"
            x: Theme.pad
            width: parent.width - 2 * x
            anchors.bottom: parent.bottom
            topPadding: 5
            bottomPadding: 6
            text: win.desk.hint
            color: Theme.muted
            font.pixelSize: Theme.small
        }
    }
    SessionSheets {
        id: sheets
        desk: win.desk
        onCloseWanted: win.close()
    }
    UWaiting {
        objectName: "working"
        z: 2
        width: parent.width
        on: win.desk.waiting || Activity.on
        name: qsTr("Working")
    }
}
