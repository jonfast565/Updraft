pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Packager
import Updraft.Style

// One command that waits for a second person, or a draft that waits for the first.
Item {
    id: pane
    required property CommandsDesk desk
    Flickable {
        anchors.fill: parent
        visible: pane.desk.chosenWaiting !== ""
        contentHeight: all.height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            x: Theme.pad
            width: parent.width - 2 * x
            topPadding: 10
            spacing: 8
            UText {
                objectName: "waitingTitle"
                width: parent.width
                text: pane.desk.waitingTitle
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            UBadge {
                objectName: "waitingLine"
                text: pane.desk.waitingLine
                tone: pane.desk.waitingTone
            }
            UText {
                objectName: "draftReason"
                width: parent.width
                visible: pane.desk.drafted
                text: pane.desk.draftReason
            }
            UText {
                objectName: "draftCaution"
                width: parent.width
                visible: text !== ""
                text: pane.desk.draftCaution
                color: Theme.tones[4]
            }
            UButton {
                objectName: "review"
                visible: !pane.desk.drafted
                kind: "main"
                text: qsTr("Review…")
                onClicked: pane.desk.review()
            }
            Row {
                visible: pane.desk.drafted
                spacing: 8
                UButton {
                    objectName: "approveDraft"
                    kind: "main"
                    text: qsTr("Approve and send…")
                    enabled: pane.desk.whyNotApprove === ""
                    why: pane.desk.whyNotApprove
                    onClicked: pane.desk.approveDraft()
                }
                UButton {
                    objectName: "denyDraft"
                    text: qsTr("Deny…")
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.denyDraft()
                }
            }
            Repeater {
                model: pane.desk.draftTexts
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
                            objectName: "draftText"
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
            Column {
                x: -Theme.pad
                width: parent.width + 2 * Theme.pad
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Repeater {
                    model: pane.desk.waitingFacts
                    UFact {
                        required name
                        required value
                        required property string key
                        width: pane.width
                    }
                }
            }
        }
    }
    UEmpty {
        objectName: "noneWaiting"
        anchors.fill: parent
        visible: pane.desk.chosenWaiting === ""
        glyph: UIcon.Check
        title: qsTr("Nothing waits for approval")
    }
}
