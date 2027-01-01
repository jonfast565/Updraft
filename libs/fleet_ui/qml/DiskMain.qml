pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// The disks of one machine: where to look at the left, the folder in the middle, the chosen file at the right, and what the machine does with its files below.
T.ApplicationWindow {
    id: win
    required property DiskDesk desk
    readonly property bool looks: desk.inSession && desk.live
    title: qsTr("%1 - Files").arg(desk.machineName)
    width: 1240
    height: 700
    minimumWidth: 860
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
            Item {
                id: places
                width: side.size
                anchors {
                    top: parent.top
                    bottom: lower.top
                }
                Item {
                    id: goes
                    width: parent.width
                    height: Theme.header
                    UField {
                        objectName: "treeSearch"
                        anchors {
                            left: parent.left
                            leftMargin: Theme.pad
                            right: goTo.visible ? goTo.left : parent.right
                            rightMargin: goTo.visible ? 6 : Theme.pad
                            verticalCenter: parent.verticalCenter
                        }
                        placeholderText: qsTr("Find a folder")
                        Accessible.name: placeholderText
                        text: win.desk.finder.text
                        onTextEdited: win.desk.finder.text = text
                        onAccepted: win.desk.finder.begin()
                        Keys.onEscapePressed: win.desk.finder.clear()
                        Keys.onDownPressed: branches.forceActiveFocus()
                    }
                    UButton {
                        id: goTo
                        objectName: "goTo"
                        visible: win.desk.places.length > 0
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.pad
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Go to")
                        menu: true
                        onClicked: known.popup(goTo, 0, goTo.height + 2)
                        UMenu {
                            id: known
                            Instantiator {
                                model: win.desk.places
                                delegate: UMenuItem {
                                    required property var modelData
                                    objectName: "place-" + modelData.path
                                    text: modelData.text
                                    onTriggered: win.desk.go(modelData.path)
                                }
                                onObjectAdded: (index, object) => known.insertItem(index, object as UMenuItem)
                                onObjectRemoved: (index, object) => known.removeItem(object as UMenuItem)
                            }
                        }
                    }
                }
                UText {
                    id: how
                    objectName: "treeSearchState"
                    anchors {
                        top: goes.bottom
                        left: parent.left
                        leftMargin: Theme.pad
                        right: parent.right
                        rightMargin: Theme.pad
                    }
                    height: visible ? implicitHeight + 6 : 0
                    visible: win.desk.finder.active && !win.desk.finder.none
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.small
                    color: Theme.muted
                    text: win.desk.finder.state
                }
                UEmpty {
                    objectName: "noFolder"
                    anchors.fill: branches
                    visible: win.desk.finder.none
                    glyph: UIcon.Search
                    title: qsTr("No folder found")
                    action: qsTr("Clear the search")
                    onTriggered: win.desk.finder.clear()
                }
                DiskTreeView {
                    id: branches
                    anchors {
                        top: how.bottom
                        bottom: parent.bottom
                        left: parent.left
                        right: parent.right
                    }
                    desk: win.desk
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
                about: qsTr("Width of the folders")
                at: places.width
                standard: 240
                least: 150
                most: Math.max(150, work.width - closer.least - 380)
            }
            DiskFolderView {
                anchors {
                    left: places.right
                    leftMargin: 1
                    right: seen.left
                    rightMargin: 1
                    top: parent.top
                    bottom: lower.top
                }
                desk: win.desk
            }
            Rectangle {
                anchors.right: seen.left
                width: 1
                height: places.height
                color: Theme.line
            }
            DiskInspectorView {
                id: seen
                anchors {
                    right: parent.right
                    top: parent.top
                    bottom: lower.top
                }
                width: closer.size
                desk: win.desk
            }
            UGrip {
                id: closer
                height: places.height
                keptAs: "files.inspector"
                about: qsTr("Width of what is looked at")
                after: true
                at: seen.x
                standard: 340
                least: 220
                most: Math.max(220, work.width - places.width - 380)
            }
            TransfersView {
                id: lower
                anchors.bottom: parent.bottom
                width: parent.width
                height: depth.size
                board: win.desk.queue
            }
            UGrip {
                id: depth
                keptAs: "files.queue"
                about: qsTr("Height of the transfers")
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
