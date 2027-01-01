pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

Item {
    id: side
    required property ConsoleDesk desk
    property bool narrow: false
    Row {
        id: brand
        x: side.narrow ? 10 : 11
        y: 8
        spacing: 8
        UBrand {
            fleet: true
            width: 24
            height: 24
        }
        UText {
            visible: !side.narrow
            text: qsTr("Updraft Fleet")
            font.weight: Font.DemiBold
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    component Group: Column {
        id: group
        required property string name
        required property var places
        width: side.width
        GroupHeading {
            visible: !side.narrow
            text: group.name
        }
        Rectangle {
            visible: side.narrow
            x: 10
            width: parent.width - 20
            height: 1
            color: Theme.line
        }
        Repeater {
            model: group.places
            NavItem {
                required property var modelData
                objectName: "place" + modelData.place
                width: group.width
                text: modelData.name
                glyph: modelData.glyph
                narrow: side.narrow
                count: modelData.place === ConsoleDesk.Machines ? side.desk.overview.needing : modelData.place === ConsoleDesk.Rollouts ? side.desk.rollouts.commands.waiting.count : modelData.place === ConsoleDesk.Software ? side.desk.software.assigned.waiting : modelData.place === ConsoleDesk.Keys ? side.desk.keys.needing : 0
                checked: side.desk.place === modelData.place
                onActiveFocusChanged: {
                    if (activeFocus) {
                        scroller.reveal(this);
                    }
                }
                onClicked: side.desk.place = modelData.place
            }
        }
    }
    Flickable {
        id: scroller
        anchors {
            left: parent.left
            right: parent.right
            top: brand.bottom
            topMargin: side.narrow ? 8 : 0
            bottom: below.top
        }
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        function reveal(it: Item): void {
            const top = it.mapToItem(all, 0, 0).y;
            contentY = Math.max(0, Math.min(top, Math.max(contentY, top + it.height - height)));
        }
        Column {
            id: all
            width: scroller.width
            Group {
                name: qsTr("Fleet")
                places: [
                    {
                        place: ConsoleDesk.Overview,
                        name: qsTr("Overview"),
                        glyph: UIcon.Overview
                    },
                    {
                        place: ConsoleDesk.Machines,
                        name: qsTr("Machines"),
                        glyph: UIcon.Computer
                    }
                ]
            }
            Group {
                name: qsTr("Work")
                places: [
                    {
                        place: ConsoleDesk.Software,
                        name: qsTr("Software"),
                        glyph: UIcon.Package
                    },
                    {
                        place: ConsoleDesk.Rollouts,
                        name: qsTr("Rollouts"),
                        glyph: UIcon.Rollout
                    },
                    {
                        place: ConsoleDesk.Transfers,
                        name: qsTr("Transfers"),
                        glyph: UIcon.Folder
                    },
                    {
                        place: ConsoleDesk.Scripts,
                        name: qsTr("Scripts"),
                        glyph: UIcon.Details
                    },
                    {
                        place: ConsoleDesk.Compliance,
                        name: qsTr("Compliance"),
                        glyph: UIcon.Shield
                    }
                ]
            }
            Group {
                name: qsTr("Admin")
                places: [
                    {
                        place: ConsoleDesk.Activity,
                        name: qsTr("Activity"),
                        glyph: UIcon.Activity
                    },
                    {
                        place: ConsoleDesk.Settings,
                        name: qsTr("Settings"),
                        glyph: UIcon.Settings
                    },
                    ...(side.desk.admin ? [
                            {
                                place: ConsoleDesk.Accounts,
                                name: qsTr("Accounts"),
                                glyph: UIcon.Person
                            }
                        ] : []),
                    {
                        place: ConsoleDesk.Keys,
                        name: qsTr("Keys"),
                        glyph: UIcon.Lock
                    }
                ]
            }
        }
    }
    Column {
        id: below
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            bottomMargin: 2
        }
        spacing: 2
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        Item {
            width: parent.width
            height: side.narrow ? 28 : Math.max(words.height + 8, 28)
            Accessible.role: Accessible.StaticText
            Accessible.name: [side.desk.connection, side.desk.server, side.desk.updated].filter(s => s !== "").join(", ")
            HoverHandler {
                id: over
            }
            UTip {
                aside: true
                shown: over.hovered && !again.hovered && text !== ""
                text: side.narrow ? side.desk.connection : side.desk.line
            }
            Rectangle {
                x: side.narrow ? 18 : 14
                y: side.narrow ? 10 : 7
                width: 8
                height: 8
                color: Theme.tones[side.desk.connectionTone]
            }
            Column {
                id: words
                visible: !side.narrow
                x: 30
                y: 4
                width: parent.width - x - (again.visible ? 30 : 4)
                UText {
                    objectName: "connection"
                    width: parent.width
                    text: side.desk.connection
                    font.pixelSize: Theme.small
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
                UText {
                    width: parent.width
                    visible: text !== ""
                    text: side.desk.server
                    font.pixelSize: Theme.fine
                    color: Theme.muted
                    elide: Text.ElideMiddle
                    wrapMode: Text.NoWrap
                }
                UText {
                    width: parent.width
                    visible: text !== ""
                    text: side.desk.updated
                    font.pixelSize: Theme.fine
                    color: Theme.muted
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
            }
            UIconButton {
                id: again
                objectName: "refresh"
                visible: !side.narrow && side.desk.configured
                anchors {
                    right: parent.right
                    rightMargin: 4
                    verticalCenter: parent.verticalCenter
                }
                text: qsTr("Refresh")
                glyph: UIcon.Refresh
                onClicked: side.desk.refresh()
            }
        }
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        NavItem {
            objectName: "updraftHelp"
            width: parent.width
            visible: HelpDoor.there
            narrow: side.narrow
            glyph: UIcon.Help
            text: qsTr("Updraft Help")
            Accessible.role: Accessible.Button
            onClicked: HelpDoor.open(side.desk.helpPage())
        }
        NavItem {
            id: who
            objectName: "account"
            width: parent.width
            narrow: side.narrow
            glyph: UIcon.Person
            text: side.desk.configured ? side.desk.account : qsTr("Sign in…")
            Accessible.role: side.desk.configured ? Accessible.ButtonMenu : Accessible.Button
            onClicked: side.desk.configured ? account.popup(who, 4, -account.height - 4) : side.desk.askToSignIn()
            UMenu {
                id: account
                UMenuItem {
                    objectName: "myAccount"
                    text: qsTr("My account…")
                    enabled: side.desk.person
                    why: qsTr("The server has not said yet who is signed in.")
                    onTriggered: side.desk.showAccount()
                }
                UMenuItem {
                    text: qsTr("Sign in as someone else…")
                    onTriggered: side.desk.askToSignIn()
                }
                UMenuItem {
                    objectName: "servers"
                    text: qsTr("Fleet servers…")
                    onTriggered: side.desk.servers.begin()
                }
                UMenuItem {
                    objectName: "showSteps"
                    visible: side.desk.steps.hidden
                    height: visible ? implicitHeight : 0
                    text: qsTr("Show how to begin")
                    onTriggered: {
                        side.desk.hideSteps(false);
                        side.desk.place = ConsoleDesk.Overview;
                    }
                }
                UMenuItem {
                    objectName: "signOut"
                    text: qsTr("Sign out")
                    onTriggered: side.desk.signOut()
                }
            }
        }
    }
}
