pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// The disks of one machine: where to look at the left, the folder in the middle, and what the machine does with its files below.
T.ApplicationWindow {
    id: win
    required property DiskDesk desk
    readonly property bool looks: desk.inSession && desk.live
    title: qsTr("%1 - Files").arg(desk.machineName)
    width: 1020
    height: 700
    minimumWidth: 720
    minimumHeight: 500
    color: Theme.page
    font.pixelSize: Theme.body
    onClosing: close => close.accepted = sheets.mayClose()
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    UHelpKey {
        where: "console.files"
    }
    Shortcut {
        sequences: [StandardKey.Refresh]
        enabled: win.looks
        onActivated: win.desk.refresh()
    }

    SessionStart {
        anchors.fill: parent
        visible: !win.desk.inSession
        desk: win.desk
        UChoice {
            objectName: "scope"
            part: "scope"
            name: qsTr("What to ask for")
            options: [qsTr("Only look and get"), qsTr("Look, get and change")]
            current: win.desk.change ? 1 : 0
            onPicked: index => win.desk.change = index === 1
        }
    }
    Item {
        anchors.fill: parent
        visible: win.desk.inSession
        Item {
            id: bar
            width: parent.width
            height: Theme.header
            UIconButton {
                id: up
                objectName: "up"
                visible: win.looks
                x: Theme.pad - 8
                anchors.verticalCenter: parent.verticalCenter
                glyph: UIcon.Back
                text: qsTr("Up to the folder it is in")
                enabled: win.desk.folder.path !== ""
                why: qsTr("There is nothing above.")
                onClicked: win.desk.up()
            }
            Crumbs {
                visible: win.looks
                anchors {
                    left: up.right
                    leftMargin: 4
                    right: ends.left
                    rightMargin: 12
                }
                height: parent.height
                crumbs: win.desk.crumbs
                onPicked: path => win.desk.go(path)
            }
            UText {
                visible: !win.looks
                x: Theme.pad
                anchors.verticalCenter: parent.verticalCenter
                text: win.desk.machineName
                font.weight: Font.DemiBold
                wrapMode: Text.NoWrap
            }
            Row {
                id: ends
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
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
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
                topMargin: visible ? 6 : 0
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
            id: work
            anchors {
                top: said.bottom
                bottom: foot.top
                left: parent.left
                right: parent.right
            }
            visible: win.looks
            UList {
                id: places
                objectName: "places"
                width: side.size
                anchors {
                    top: parent.top
                    bottom: lower.top
                }
                name: qsTr("Places")
                chosen: win.desk.folder.path
                model: win.desk.places
                onPicked: path => win.desk.go(path)
                delegate: UListRow {
                    id: place
                    required property var modelData
                    key: modelData.path
                    text: modelData.text
                    selected: key === win.desk.folder.path
                    lead: UIcon {
                        name: place.modelData.glyph
                        color: Theme.muted
                    }
                }
            }
            Rectangle {
                x: places.width
                width: 1
                height: places.height
                color: Theme.line
            }
            UGrip {
                id: side
                height: places.height
                keptAs: "files.places"
                about: qsTr("Width of the places")
                at: places.width
                standard: 190
                least: 130
                most: Math.max(130, work.width - 480)
            }
            DiskFolderView {
                anchors {
                    left: places.right
                    leftMargin: 1
                    right: parent.right
                    top: parent.top
                    bottom: lower.top
                }
                desk: win.desk
            }
            DiskQueueView {
                id: lower
                anchors.bottom: parent.bottom
                width: parent.width
                height: depth.size
                desk: win.desk
            }
            UGrip {
                id: depth
                keptAs: "files.queue"
                about: qsTr("Height of the operations")
                flat: true
                after: true
                at: lower.y
                standard: 190
                least: 90
                most: Math.max(90, work.height - 240)
            }
        }
        Item {
            id: foot
            anchors.bottom: parent.bottom
            width: parent.width
            height: hint.height
            Rectangle {
                visible: win.looks
                width: parent.width
                height: 1
                color: Theme.line
            }
            UText {
                id: hint
                objectName: "hint"
                x: Theme.pad
                width: parent.width - 2 * x
                topPadding: 5
                bottomPadding: 6
                text: win.desk.hint
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
    }
    SessionSheets {
        id: sheets
        desk: win.desk
        onCloseWanted: win.close()
    }
    USheet {
        id: naming
        objectName: "nameSheet"
        title: win.desk.naming.title
        verb: win.desk.naming.verb
        ready: win.desk.naming.problem === ""
        first: box
        onAccepted: win.desk.naming.give()
        FormField {
            width: parent.width
            label: qsTr("Name")
            problem: box.edited ? win.desk.naming.problem : ""
            UField {
                id: box
                property bool edited: false
                objectName: "newName"
                width: parent.width
                text: win.desk.naming.text
                wrong: edited && win.desk.naming.problem !== ""
                Accessible.name: qsTr("Name")
                onTextEdited: {
                    edited = true;
                    win.desk.naming.text = text;
                }
                onAccepted: {
                    if (naming.ready) {
                        naming.accept();
                    }
                }
            }
        }
        Connections {
            target: win.desk.naming
            function onAsked(): void {
                box.edited = false;
                naming.open();
                box.selectAll();
            }
        }
    }
    UWaiting {
        objectName: "working"
        z: 2
        width: parent.width
        on: win.desk.waiting || Activity.on
        name: qsTr("Working")
    }
}
