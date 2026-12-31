pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Who gets the script and its limits, and the buttons that run it.
Item {
    id: side
    required property ScriptEditorDesk desk
    Rectangle {
        width: 1
        height: parent.height
        color: Theme.line
    }
    Flickable {
        id: flick
        anchors {
            left: parent.left
            leftMargin: Theme.pad
            right: parent.right
            top: parent.top
            bottom: foot.top
        }
        contentHeight: form.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: form
            width: parent.width - Theme.pad
            topPadding: 8
            bottomPadding: 10
            spacing: 8
            TargetPicker {
                width: parent.width
                model: side.desk.target
            }
            UButton {
                objectName: "useSelection"
                visible: side.desk.selection > 0
                x: -7
                kind: "quiet"
                text: qsTr("Use the console's selection (%1)").arg(side.desk.selection)
                onClicked: side.desk.useSelection()
            }
            UText {
                objectName: "editorReach"
                width: parent.width
                visible: text !== ""
                text: side.desk.reach
                font.weight: Font.Medium
            }
            MissedNote {
                width: parent.width
                missed: side.desk.missed
            }
            FormField {
                width: parent.width
                label: qsTr("Arguments")
                problem: side.desk.argumentsProblem
                UField {
                    objectName: "editorArguments"
                    width: parent.width
                    text: side.desk.arguments
                    placeholderText: qsTr("None")
                    wrong: side.desk.argumentsProblem !== ""
                    Accessible.name: qsTr("Arguments")
                    onTextEdited: side.desk.arguments = text
                }
            }
            ChecksEntry {
                width: parent.width
                model: side.desk.checks
            }
            Row {
                width: parent.width
                spacing: 12
                FormField {
                    width: (parent.width - 12) / 2
                    label: qsTr("Time limit (minutes)")
                    problem: side.desk.limitProblem
                    UField {
                        objectName: "editorLimit"
                        width: parent.width
                        text: side.desk.limit
                        wrong: side.desk.limitProblem !== ""
                        inputMethodHints: Qt.ImhDigitsOnly
                        Accessible.name: qsTr("Time limit in minutes")
                        onTextEdited: side.desk.limit = text
                    }
                }
                FormField {
                    width: (parent.width - 12) / 2
                    label: qsTr("Valid for")
                    USelect {
                        objectName: "editorPeriod"
                        width: parent.width
                        model: side.desk.periods
                        currentIndex: side.desk.period
                        Accessible.name: qsTr("Valid for")
                        onActivated: index => side.desk.period = index
                    }
                }
            }
        }
    }
    Column {
        id: foot
        anchors {
            left: parent.left
            leftMargin: Theme.pad
            right: parent.right
            rightMargin: Theme.pad
            bottom: parent.bottom
            bottomMargin: 10
        }
        spacing: 6
        Rectangle {
            x: -Theme.pad + 1
            width: side.width - 1
            height: 1
            color: Theme.line
        }
        UText {
            objectName: "whyNotRun"
            width: parent.width
            visible: text !== ""
            text: side.desk.whyNotRun
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        Flow {
            width: parent.width
            spacing: 8
            UButton {
                objectName: "run"
                kind: "main"
                text: qsTr("Run…")
                enabled: side.desk.whyNotRun === ""
                why: side.desk.whyNotRun
                onClicked: side.desk.run()
            }
            UButton {
                objectName: "runAgain"
                visible: side.desk.again !== ""
                text: side.desk.againAsks ? qsTr("Run again…") : qsTr("Run again")
                Accessible.name: qsTr("Run again on %1").arg(side.desk.again)
                enabled: side.desk.whyNotAgain === ""
                why: side.desk.whyNotAgain
                onClicked: side.desk.runAgain()
            }
            UButton {
                objectName: "stage"
                visible: side.desk.canStage
                text: qsTr("Stage as rollout…")
                enabled: side.desk.whyNotStage === ""
                why: side.desk.whyNotStage
                onClicked: side.desk.stage()
            }
        }
        UText {
            objectName: "againWhere"
            width: parent.width
            visible: side.desk.again !== ""
            text: qsTr("Again: on %1").arg(side.desk.again)
            color: Theme.muted
            font.pixelSize: Theme.small
        }
    }
}
