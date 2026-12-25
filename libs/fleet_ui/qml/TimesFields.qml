pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Now, or by itself at times of its own.
Column {
    id: fields
    required property TimesForm form
    spacing: 8
    Item {
        width: parent.width
        height: when.height
        UChoice { id: when; objectName: "when"; x: -8; part: "when"; name: qsTr("When"); options: [qsTr("Run now"), qsTr("On a schedule")]; current: fields.form.on ? 1 : 0; onPicked: index => fields.form.on = index === 1 }
        UInfo { anchors.right: parent.right; visible: fields.form.on; about: qsTr("scheduled scripts"); words: fields.form.about }
    }
    Column {
        visible: fields.form.on
        width: parent.width
        spacing: 8
        FormField {
            width: parent.width
            label: qsTr("Name")
            problem: fields.form.nameProblem
            UField { objectName: "taskName"; width: parent.width; text: fields.form.name; wrong: fields.form.nameProblem !== ""; Accessible.name: qsTr("Name of the schedule"); onTextEdited: fields.form.name = text }
        }
        FormField {
            width: parent.width
            label: qsTr("Repeats")
            Row {
                spacing: 8
                USelect { objectName: "taskKind"; width: 240; model: fields.form.kinds; currentIndex: fields.form.kind; Accessible.name: qsTr("Repeats"); onActivated: index => fields.form.kind = index }
                USelect { objectName: "taskInterval"; visible: fields.form.kind === TimesForm.Every; width: 200; model: fields.form.intervals; currentIndex: fields.form.interval; Accessible.name: qsTr("How often"); onActivated: index => fields.form.interval = index }
            }
        }
        FormField {
            visible: fields.form.kind === TimesForm.Daily
            width: parent.width
            label: qsTr("Only on")
            hint: qsTr("None ticked: every day")
            Flow {
                width: parent.width
                spacing: 4
                Repeater {
                    model: fields.form.days
                    UCheck { required property var modelData; required property int index; objectName: "taskDay" + index; text: modelData.text; Accessible.name: modelData.name; on: modelData.on; onClicked: fields.form.toggleDay(index) }
                }
            }
        }
        Row {
            spacing: 16
            FormField {
                visible: fields.form.kind !== TimesForm.Every
                width: 150
                label: qsTr("Time on the machine")
                problem: fields.form.timeProblem
                UField { objectName: "taskTime"; width: 100; text: fields.form.time; wrong: fields.form.timeProblem !== ""; Accessible.name: qsTr("Time on the machine"); onTextEdited: fields.form.time = text }
            }
            FormField {
                width: 200
                label: fields.form.kind === TimesForm.Once ? qsTr("Date") : qsTr("Last day")
                problem: fields.form.dateProblem
                UField { objectName: "taskDate"; width: 130; text: fields.form.date; wrong: fields.form.dateProblem !== ""; Accessible.name: fields.form.kind === TimesForm.Once ? qsTr("Date") : qsTr("Last day"); onTextEdited: fields.form.date = text }
            }
            FormField {
                visible: fields.form.kind !== TimesForm.Every
                width: 200
                label: qsTr("If it was off, run within")
                USelect { objectName: "taskWait"; width: 160; model: fields.form.waits; currentIndex: fields.form.wait; Accessible.name: qsTr("If the machine was off, run within"); onActivated: index => fields.form.wait = index }
            }
        }
    }
}
