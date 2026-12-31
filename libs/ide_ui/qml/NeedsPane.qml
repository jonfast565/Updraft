pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// What a computer needs before the program is installed.
FocusScope {
    id: pane
    required property NeedsForm form
    function begin(): void {
        forceActiveFocus();
        (systems.itemAt(0) as NeedLine)?.nextItemInFocusChain().forceActiveFocus();
    }

    component Heading: UText {
        font.weight: Font.DemiBold
        anchors.verticalCenter: parent?.verticalCenter
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    component Rule: Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    FormScroll {
        anchors.fill: parent
        bottomMargin: Theme.pad
        Column {
            id: all
            x: Theme.pad
            y: Theme.pad
            width: Math.min(560, pane.width - 2 * Theme.pad)
            spacing: 6
            Row {
                spacing: 4
                Heading {
                    text: qsTr("Systems")
                }
                UInfo {
                    about: qsTr("systems")
                    article: "write-an-installer"
                    words: qsTr("Tick the systems it runs on, with the oldest version if that matters. None ticked: it isn't checked. Windows 11 is 10.0.22000 and Windows 10 is 10.0; on Linux it is the version of the kernel.")
                }
            }
            Repeater {
                id: systems
                model: pane.form.systems
                NeedLine {
                    required property NeedRow modelData
                    entry: modelData
                    ticks: true
                }
            }
            Rule {}
            Row {
                height: Theme.control
                Heading {
                    text: qsTr("Hardware")
                }
            }
            Repeater {
                model: pane.form.sizes
                NeedLine {
                    required property NeedRow modelData
                    entry: modelData
                }
            }
            Rule {}
            Item {
                width: parent.width
                height: Theme.control
                Row {
                    spacing: 4
                    Heading {
                        text: qsTr("Other programs")
                    }
                    UInfo {
                        about: qsTr("other programs")
                        words: qsTr("Runtimes and programs that have to be there, with the oldest version that will do. Another program is looked for by its command, as in python3. To bring a runtime's installer along, add /installer to its line in the script.")
                    }
                }
                UButton {
                    id: add
                    objectName: "addNeed"
                    anchors.right: parent.right
                    text: qsTr("Add")
                    Accessible.name: qsTr("Add a program it needs")
                    menu: true
                    onClicked: kinds.popup(add, add.width - kinds.width, add.height + 4)
                    UMenu {
                        id: kinds
                        Instantiator {
                            model: pane.form.runtimes
                            onObjectAdded: (index, object) => kinds.insertItem(index, object as T.MenuItem)
                            onObjectRemoved: (index, object) => kinds.removeItem(object as T.MenuItem)
                            UMenuItem {
                                required property int index
                                required property string modelData
                                objectName: "runtime" + index
                                text: modelData
                                onTriggered: pane.form.addRuntime(index)
                            }
                        }
                        UMenuItem {
                            objectName: "otherProgram"
                            text: qsTr("Other program")
                            onTriggered: pane.form.addProgram()
                        }
                    }
                }
            }
            UText {
                objectName: "needSaid"
                width: parent.width
                visible: text !== ""
                text: pane.form.said
                color: Theme.tones[5]
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            UText {
                visible: programs.count === 0
                text: qsTr("None")
                color: Theme.muted
            }
            Repeater {
                id: programs
                model: pane.form.programs
                NeedLine {
                    required property NeedRow modelData
                    entry: modelData
                    removes: true
                }
            }
            Rule {}
            Row {
                spacing: 4
                UButton {
                    objectName: "checkHere"
                    text: pane.form.checking ? qsTr("Checking…") : qsTr("Check this computer")
                    enabled: !pane.form.checking
                    onClicked: pane.form.checkHere()
                }
                UInfo {
                    about: qsTr("the check")
                    words: qsTr("Runs setup's checks on this computer and changes nothing. It runs the commands that find the programs, and the script's own Requires check functions.")
                }
            }
            Column {
                objectName: "results"
                visible: pane.form.results.length > 0
                width: parent.width
                spacing: 4
                Accessible.role: Accessible.List
                Accessible.name: qsTr("What this computer has")
                Repeater {
                    model: pane.form.results
                    Item {
                        id: result
                        required property var modelData
                        width: parent.width
                        height: Math.max(20, told.height)
                        Accessible.role: Accessible.ListItem
                        Accessible.name: told.text
                        UIcon {
                            id: mark
                            y: 2
                            width: 16
                            height: 16
                            name: result.modelData.tone === 5 ? UIcon.Alert : result.modelData.tone === 3 ? UIcon.Check : UIcon.Info
                            color: Theme.tones[result.modelData.tone]
                        }
                        UText {
                            id: told
                            anchors {
                                left: mark.right
                                leftMargin: 8
                                right: parent.right
                            }
                            text: result.modelData.text
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }
    }
    Connections {
        target: pane.form
        function onAdded(): void {
            Qt.callLater(() => {
                const it = (programs.itemAt(programs.count - 1) as NeedLine)?.first as UField;
                if (it) {
                    it.forceActiveFocus();
                    it.selectAll();
                }
            });
        }
    }
}
