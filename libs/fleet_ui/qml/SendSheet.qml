pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Forms

// Sending a command: what, for whom, and a review.
USheet {
    id: sheet
    required property SendDesk desk
    readonly property int most: (T.Overlay.overlay?.height ?? 720) - 190
    objectName: "sendSheet"
    title: qsTr("Send")
    width: Math.min(desk.form.wide ? 860 : 600, (T.Overlay.overlay?.width ?? 640) - 40)
    stays: true
    backs: desk.step > SendDesk.What && !desk.sending
    verb: desk.verb
    ready: desk.whyNot === ""
    why: desk.whyNot
    onSubmitted: desk.next()
    onBack: desk.back()
    onClosed: desk.close()
    Connections {
        target: sheet.desk
        function onAsked(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    UChoice {
        objectName: "steps"
        name: qsTr("Steps")
        options: [qsTr("What"), qsTr("For"), qsTr("Review")]
        current: sheet.desk.step
        enabled: !sheet.desk.sending
        onPicked: index => sheet.desk.goTo(index)
    }
    Flickable {
        id: flick
        width: parent.width + 12   // its scroll bar is in the margin
        height: Math.min(contentHeight, sheet.most)
        contentHeight: pages.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        // Whoever goes through it by keyboard sees where they are, and the line under it.
        readonly property Item at: Window.activeFocusItem
        onAtChanged: Qt.callLater(show)
        function show(): void {
            for (let i = at; i; i = i.parent) {
                if (i === pages) {
                    break;
                }
                if (i.parent === null) {
                    return;
                }
            }
            if (!at) {
                return;
            }
            const top = at.mapToItem(pages, 0, 0).y, end = top + Math.min(at.height, height);
            contentY = Math.max(0, Math.min(contentHeight - height, top - 24 < contentY ? top - 24 : end + 28 > contentY + height ? end + 28 - height : contentY));
        }
        Column {
            id: pages
            width: flick.width - 12
            Column {
                visible: sheet.desk.step === SendDesk.What
                width: parent.width
                spacing: 8
                FormField {
                    width: parent.width
                    label: qsTr("Action")
                    USelect {
                        objectName: "action"
                        width: parent.width
                        model: sheet.desk.actions.map(a => qsTr("%1: %2").arg(a.group).arg(a.text))
                        whys: sheet.desk.actionWhys
                        currentIndex: sheet.desk.actions.findIndex(a => a.key === sheet.desk.action)
                        Accessible.name: qsTr("Action")
                        onActivated: index => sheet.desk.action = sheet.desk.actions[index].key
                    }
                }
                Loader {
                    id: fields
                    width: parent.width
                    sourceComponent: sheet.desk.form instanceof PackagesForm ? packages : sheet.desk.form instanceof FileForm ? files : sheet.desk.form instanceof FetchForm ? fetch : sheet.desk.form instanceof CollectForm ? collect : sheet.desk.form instanceof MessageForm ? message : sheet.desk.form instanceof LocalAccountForm ? account : sheet.desk.form instanceof BootProfilesForm ? netboot : sheet.desk.form instanceof VmListForm ? vms : plain
                }
                Component {
                    id: plain
                    SendAction {
                        form: sheet.desk.form as ActionForm
                    }
                }
                Component {
                    id: packages
                    SendPackages {
                        form: sheet.desk.form as PackagesForm
                    }
                }
                Component {
                    id: fetch
                    SendFetch {
                        form: sheet.desk.form as FetchForm
                    }
                }
                Component {
                    id: files
                    SendFiles {
                        form: sheet.desk.form as FileForm
                    }
                }
                Component {
                    id: collect
                    SendCollect {
                        form: sheet.desk.form as CollectForm
                    }
                }
                Component {
                    id: message
                    SendMessage {
                        form: sheet.desk.form as MessageForm
                    }
                }
                Component {
                    id: account
                    SendAccount {
                        form: sheet.desk.form as LocalAccountForm
                    }
                }
                Component {
                    id: netboot
                    SendNetboot {
                        scrolled: flick.contentY - fields.y
                        room: flick.height
                        form: sheet.desk.form as BootProfilesForm
                    }
                }
                Component {
                    id: vms
                    SendVms {
                        scrolled: flick.contentY - fields.y
                        room: flick.height
                        form: sheet.desk.form as VmListForm
                    }
                }
            }
            Column {
                visible: sheet.desk.step === SendDesk.For
                width: parent.width
                spacing: 8
                TargetPicker {
                    width: parent.width
                    model: sheet.desk.target
                }
                SendReach {
                    width: parent.width
                    desk: sheet.desk
                }
                MissedNote {
                    width: parent.width
                    missed: sheet.desk.missed
                    canLeaveOut: sheet.desk.canLeaveOut
                    leaveOut: sheet.desk.leaveOut
                    onToggled: sheet.desk.leaveOut = !sheet.desk.leaveOut
                }
            }
            SendReview {
                visible: sheet.desk.step === SendDesk.Review
                enabled: !sheet.desk.sending
                width: parent.width
                desk: sheet.desk
            }
        }
    }
    Item {
        visible: sheet.desk.sending
        width: parent.width
        height: Theme.control
        UText {
            id: going
            height: parent.height
            verticalAlignment: Text.AlignVCenter
            text: sheet.desk.sent < 0 ? qsTr("Counting") : qsTr("Sending the files, %1%").arg(Math.floor(sheet.desk.sent * 100))
            wrapMode: Text.NoWrap
        }
        UBar {
            objectName: "sendingBar"
            anchors {
                left: going.right
                leftMargin: 12
                right: halt.left
                rightMargin: 12
                verticalCenter: parent.verticalCenter
            }
            value: Math.max(0, sheet.desk.sent)
            name: qsTr("Sending the files")
        }
        UButton {
            id: halt
            objectName: "stopSending"
            anchors.right: parent.right
            text: qsTr("Stop")
            Accessible.name: qsTr("Stop sending the files")
            onClicked: sheet.desk.stopSending()
        }
    }
}
