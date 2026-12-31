pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Packager
import Updraft.Style

// The one question before a script is approved: exactly what will run, where, and with which key.
USheet {
    id: sheet
    required property RunReview desk
    property bool here: true   // the window it is in is the one that is used
    readonly property int most: (T.Overlay.overlay?.height ?? 720) - 150
    objectName: "runSheet"
    title: qsTr("Run this script?")
    width: Math.min(640, (T.Overlay.overlay?.width ?? 680) - 40)
    stays: true
    verb: desk.verb
    ready: desk.whyNot === ""
    why: desk.whyNot
    first: desk.counts ? counted : null
    onSubmitted: desk.run()
    onClosed: desk.close()
    Connections {
        target: sheet.desk
        function onAsked(): void {
            if (sheet.here) {
                sheet.open();
            }
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    Flickable {
        id: flick
        width: parent.width
        height: Math.min(contentHeight, sheet.most)
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: parent.width - 12
            spacing: 8
            UText {
                objectName: "runReach"
                width: parent.width
                text: sheet.desk.reach
                font.weight: Font.DemiBold
            }
            Repeater {
                model: sheet.desk.warnings
                Item {
                    id: line
                    required property string modelData
                    width: all.width
                    height: told.height
                    UIcon {
                        width: 16
                        height: 16
                        y: 1
                        name: UIcon.Alert
                        color: Theme.tones[4]
                    }
                    UText {
                        id: told
                        objectName: "runWarning"
                        x: 24
                        width: parent.width - x
                        text: line.modelData
                    }
                }
            }
            MissedNote {
                id: cannot
                width: parent.width
                missed: sheet.desk.missed
                canLeaveOut: sheet.desk.canLeaveOut
                leaveOut: sheet.desk.leaveOut
                onToggled: sheet.desk.leaveOut = !sheet.desk.leaveOut
            }
            FormField {
                visible: sheet.desk.counts
                width: parent.width
                label: qsTr("Type %1, the number of machines").arg(sheet.desk.expected)
                UField {
                    id: counted
                    objectName: "runCounted"
                    width: 120
                    text: sheet.desk.counted
                    Accessible.name: qsTr("Number of machines")
                    onTextEdited: sheet.desk.counted = text
                }
            }
            TimesFields {
                width: parent.width
                form: sheet.desk.times
            }
            KeyEntry {
                objectName: "runKey"
                width: parent.width
                model: sheet.desk.key
            }
            Item {
                visible: seal.text !== "" || cannot.visible   // the explanation also says what to do about those that can't get it
                width: parent.width
                height: Math.max(seal.height, info.height)
                ToneNote {
                    id: seal
                    objectName: "runSeal"
                    width: parent.width - info.width - 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: sheet.desk.readers !== "" ? sheet.desk.readers : qsTr("Encrypted for each machine.")
                    tone: 1
                }
                UInfo {
                    id: info
                    anchors.right: parent.right
                    about: qsTr("who can read a script")
                    article: "run-a-script"
                    words: sheet.desk.aboutReaders
                }
            }
            ToneNote {
                objectName: "runSecond"
                width: parent.width
                text: sheet.desk.second
                tone: 2
            }
            Column {
                x: -Theme.pad
                width: parent.width + Theme.pad
                Repeater {
                    model: sheet.desk.facts
                    UFact {
                        required property var modelData
                        width: all.width + Theme.pad
                        name: modelData.name
                        value: modelData.value
                    }
                }
            }
            FormField {
                width: parent.width
                label: qsTr("SHA-256 of the script text")
                Item {
                    width: parent.width
                    height: Math.max(sum.height, copy.height)
                    USelectable {
                        id: sum
                        objectName: "runFingerprint"
                        width: parent.width - copy.width - 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: sheet.desk.fingerprint
                        font.family: Theme.mono
                        font.pixelSize: Theme.small
                        wrapMode: TextEdit.WrapAnywhere
                        Accessible.name: qsTr("Fingerprint of the script text: %1").arg(text)
                    }
                    UButton {
                        id: copy
                        objectName: "runCopy"
                        anchors.right: parent.right
                        text: qsTr("Copy")
                        Accessible.name: qsTr("Copy the fingerprint")
                        onClicked: sheet.desk.copyFingerprint()
                    }
                }
            }
            Repeater {
                model: sheet.desk.notes
                UText {
                    required property string modelData
                    width: all.width
                    text: modelData
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
            }
            UButton {
                objectName: "runStage"
                visible: sheet.desk.canStage
                x: -7
                kind: "quiet"
                text: qsTr("Stage as rollout…")
                onClicked: sheet.desk.stage()
            }
            UText {
                objectName: "runProblem"
                width: parent.width
                visible: text !== ""
                text: sheet.desk.problem
                color: Theme.tones[5]
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
}
