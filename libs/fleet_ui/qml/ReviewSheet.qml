pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Packager
import Updraft.Style

// All of a command that waits for a second person: who approved it first, and approve or deny.
USheet {
    id: sheet
    required property ReviewDesk desk
    readonly property int most: (T.Overlay.overlay?.height ?? 720) - 150
    objectName: "reviewSheet"
    title: desk.title
    width: Math.min(640, (T.Overlay.overlay?.width ?? 680) - 40)
    stays: true
    verb: qsTr("Approve")
    ready: desk.whyNot === ""
    why: desk.whyNot
    onSubmitted: desk.approve()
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
    Flickable {
        width: parent.width
        height: Math.min(contentHeight, sheet.most)
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: parent.width - 2
            spacing: 8
            Item {
                width: parent.width
                height: who.height
                UIcon {
                    width: 16
                    height: 16
                    y: 1
                    name: sheet.desk.genuine ? UIcon.Check : UIcon.Alert
                    color: Theme.tones[sheet.desk.genuine ? 3 : 5]
                }
                UText {
                    id: who
                    objectName: "first"
                    x: 24
                    width: parent.width - x
                    text: sheet.desk.first
                }
            }
            UText {
                objectName: "reviewNote"
                width: parent.width
                visible: text !== ""
                text: sheet.desk.note
                color: Theme.tones[4]
            }
            Column {
                width: parent.width
                Repeater {
                    model: sheet.desk.facts
                    UFact {
                        required name
                        required value
                        required property string key
                        width: all.width
                    }
                }
            }
            Repeater {
                model: sheet.desk.texts
                FormField {
                    id: part
                    required property var modelData
                    width: all.width
                    label: modelData.name
                    Rectangle {
                        width: parent.width
                        height: body.height + 12
                        color: Theme.ground
                        border {
                            width: 1
                            color: Theme.line
                        }
                        USelectable {
                            id: body
                            x: 8
                            y: 6
                            width: parent.width - 16
                            text: part.modelData.text
                            font.family: Theme.mono
                            font.pixelSize: Theme.small
                            wrapMode: TextEdit.WrapAnywhere
                            Accessible.name: part.modelData.name
                        }
                    }
                }
            }
            KeyEntry {
                wanted: sheet.desk.whyNotDeny === "" && sheet.desk.genuine
                width: parent.width
                model: sheet.desk.key
            }
            UButton {
                objectName: "decline"
                x: -7
                kind: "quiet"
                text: qsTr("Deny…")
                enabled: sheet.desk.whyNotDeny === ""
                why: sheet.desk.whyNotDeny
                onClicked: denying.open()
            }
            UText {
                objectName: "reviewProblem"
                width: parent.width
                visible: text !== ""
                text: sheet.desk.problem
                color: Theme.tones[5]
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
    USheet {
        id: denying
        objectName: "denySheet"
        title: qsTr("Deny this command?")
        words: qsTr("It is taken off the server and no machine runs it. To do it after all, it has to be sent anew.")
        verb: qsTr("Deny")
        danger: true
        onAccepted: sheet.desk.deny()
    }
}
