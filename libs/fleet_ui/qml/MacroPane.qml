pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms
import Updraft.Fleet.Sessions

// A macro as a form: what it is called, its steps, the chosen step's fields, and what to do with it.
Item {
    id: side
    required property DesktopDesk desk
    readonly property MacroForm form: desk.macro
    readonly property string noStep: form.kind < 0 ? qsTr("Choose a step first.") : ""
    clip: true
    Rectangle {
        width: 1
        height: parent.height
        color: Theme.line
    }
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Macro")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Row {
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            spacing: 6
            UButton {
                objectName: "openMacro"
                kind: "quiet"
                enabled: !side.desk.recording
                why: qsTr("Stop recording first.")
                text: qsTr("Open…")
                Accessible.name: qsTr("Open a macro file")
                onClicked: side.desk.openMacro()
            }
            UButton {
                objectName: "saveMacro"
                kind: "quiet"
                enabled: side.form.whyNot === ""
                why: side.form.whyNot
                text: qsTr("Save…")
                Accessible.name: qsTr("Save the macro as a file")
                onClicked: side.form.save()
            }
        }
    }
    Column {
        id: head
        anchors.top: header.bottom
        x: Theme.pad
        width: parent.width - 2 * x
        spacing: 8
        FormField {
            width: parent.width
            label: qsTr("Name")
            problem: side.form.nameProblem
            UField {
                objectName: "macroName"
                width: parent.width
                text: side.form.name
                wrong: side.form.nameProblem !== ""
                Accessible.name: qsTr("Name of the macro")
                onTextEdited: side.form.name = text
            }
        }
        Row {
            width: parent.width
            spacing: 12
            FormField {
                width: (parent.width - 12) / 2
                label: side.desk.displays.length > 0 ? qsTr("Display") : qsTr("Display, from 0")
                problem: side.form.displayProblem
                USelect {
                    objectName: "macroDisplays"
                    visible: side.desk.displays.length > 0
                    width: parent.width
                    model: side.desk.displays
                    currentIndex: Number(side.form.display) < count ? Number(side.form.display) : -1
                    displayText: currentIndex < 0 ? qsTr("Display %1").arg(side.form.display) : currentText
                    Accessible.name: qsTr("Display")
                    onActivated: index => side.form.display = String(index)
                }
                UField {
                    objectName: "macroDisplay"
                    visible: side.desk.displays.length === 0
                    width: parent.width
                    text: side.form.display
                    wrong: side.form.displayProblem !== ""
                    Accessible.name: qsTr("Display, from 0")
                    onTextEdited: side.form.display = text
                }
            }
            FormField {
                width: (parent.width - 12) / 2
                label: qsTr("Times")
                problem: side.form.repeatProblem
                UField {
                    objectName: "macroRepeat"
                    width: parent.width
                    text: side.form.repeat
                    wrong: side.form.repeatProblem !== ""
                    Accessible.name: qsTr("How many times")
                    onTextEdited: side.form.repeat = text
                }
            }
        }
        Item {
            width: parent.width
            height: Theme.control
            UText {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Steps")
                font.weight: Font.Medium
            }
            Row {
                anchors.right: parent.right
                spacing: 2
                UButton {
                    objectName: "stepUp"
                    kind: "quiet"
                    enabled: side.form.kind >= 0 && !side.form.first
                    why: side.noStep
                    text: qsTr("Up")
                    Accessible.name: qsTr("Move the step up")
                    onClicked: side.form.move(-1)
                }
                UButton {
                    objectName: "stepDown"
                    kind: "quiet"
                    enabled: side.form.kind >= 0 && !side.form.last
                    why: side.noStep
                    text: qsTr("Down")
                    Accessible.name: qsTr("Move the step down")
                    onClicked: side.form.move(1)
                }
                UButton {
                    objectName: "stepRemove"
                    kind: "quiet"
                    enabled: side.form.kind >= 0
                    why: side.noStep
                    text: qsTr("Remove")
                    Accessible.name: qsTr("Remove the step")
                    onClicked: side.form.remove()
                }
                UButton {
                    id: adder
                    objectName: "stepAdd"
                    menu: true
                    enabled: side.form.whyNotAdd === ""
                    why: side.form.whyNotAdd
                    text: qsTr("Add")
                    Accessible.name: qsTr("Add a step")
                    onClicked: kinds.popup(adder, 0, adder.height + 2)
                }
            }
        }
    }
    UMenu {
        id: kinds
        objectName: "stepKinds"
        Repeater {
            model: side.form.kinds
            UMenuItem {
                required property string modelData
                required property int index
                objectName: "addKind" + index
                text: modelData
                onTriggered: side.form.add(index)
            }
        }
    }
    UList {
        id: steps
        objectName: "steps"
        anchors {
            top: head.bottom
            topMargin: 4
            bottom: editor.top
            left: parent.left
            leftMargin: 1
            right: parent.right
        }
        name: qsTr("Steps")
        model: side.form.steps
        chosen: side.form.chosen
        onPicked: key => side.form.chosen = key
        delegate: UListRow {
            required property int number
            required property string what
            required property string words
            required property string problem
            objectName: "step" + number
            text: qsTr("%1  %2").arg(number).arg(what)
            line: problem !== "" ? problem : words
            tone: problem !== "" ? 5 : 1
            selected: key === steps.chosen
        }
    }
    UText {
        objectName: "noSteps"
        anchors {
            top: steps.top
            topMargin: 12
            left: steps.left
            leftMargin: Theme.pad
            right: steps.right
            rightMargin: Theme.pad
        }
        visible: side.form.steps.count === 0
        text: side.desk.recording ? qsTr("Recording.") : qsTr("No steps yet.")
        color: Theme.muted
    }
    MacroStepEditor {
        id: editor
        anchors {
            bottom: foot.top
            left: parent.left
            right: parent.right
        }
        form: side.form
    }
    Column {
        id: foot
        anchors.bottom: parent.bottom
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 8
        bottomPadding: 10
        spacing: 6
        UText {
            objectName: "macroProblem"
            width: parent.width
            visible: text !== ""
            text: side.form.problem
            color: Theme.tones[5]
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        UText {
            objectName: "macroNote"
            width: parent.width
            visible: text !== ""
            text: side.desk.note
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        UText {
            objectName: "macroLength"
            width: parent.width
            visible: text !== ""
            text: side.form.length
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        Act {
            name: "record"
            says: side.desk.recording ? qsTr("Stop") : qsTr("Record")
            asks: side.desk.recordAsks
            whyNot: side.desk.whyNotRecord
            button.Accessible.name: side.desk.recording ? qsTr("Stop recording") : qsTr("Record what I do")
            onClicked: side.desk.record()
        }
        Act {
            name: "play"
            says: side.desk.playing ? qsTr("Stop") : qsTr("Play")
            whyNot: side.desk.whyNotPlay
            button.Accessible.name: side.desk.playing ? qsTr("Stop the macro") : qsTr("Play the macro in this session")
            onClicked: side.desk.play()
        }
        Act {
            name: "sendMacro"
            says: qsTr("Send")
            asks: true
            whyNot: side.desk.whyNotSend
            button.Accessible.name: qsTr("Send the macro as an approved command, to run without a session")
            onClicked: side.desk.send()
        }
    }
    component Act: Row {
        id: act
        property alias button: press
        property string whyNot
        property string name
        property string says
        property bool asks: false
        signal clicked
        width: parent.width
        spacing: 10
        UButton {
            id: press
            objectName: act.name
            width: 84
            enabled: act.whyNot === ""
            why: act.whyNot
            text: act.asks ? qsTr("%1…").arg(act.says) : act.says
            onClicked: act.clicked()
        }
        UText {
            objectName: act.name + "Why"
            width: parent.width - press.width - 10
            height: Math.max(implicitHeight, Theme.control)
            verticalAlignment: Text.AlignVCenter
            text: act.whyNot
            color: Theme.muted
            font.pixelSize: Theme.small
        }
    }
}
