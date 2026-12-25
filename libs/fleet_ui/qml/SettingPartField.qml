pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One field of a setting that has parts of its own, with the control that fits it.
FormField {
    id: part
    required property SettingForm form
    required property string key
    required property int kind
    required property string text
    required property var options
    required property int option
    Loader {
        width: parent.width
        sourceComponent: part.kind === SettingForm.PartChoice ? choice : part.kind === SettingForm.PartDays ? days : part.kind === SettingForm.PartLines ? lines : part.options.length > 0 ? known : line
    }
    Component { id: line; UField { objectName: "part-" + part.key; text: part.text; wrong: part.problem !== ""; Accessible.name: part.label; onTextEdited: part.form.setPart(part.key, text) } }
    Component { id: known; SuggestField { objectName: "part-" + part.key; options: part.options; text: part.text; wrong: part.problem !== ""; name: part.label; onEdited: text => part.form.setPart(part.key, text) } }
    Component { id: lines; UArea { objectName: "part-" + part.key; text: part.text; wrong: part.problem !== ""; Accessible.name: part.label; onTextChanged: if (activeFocus) part.form.setPart(part.key, text) } }
    Component { id: choice; USelect { objectName: "part-" + part.key; model: part.options; currentIndex: part.option; Accessible.name: part.label; onActivated: index => part.form.setPart(part.key, String(index)) } }
    Component {
        id: days
        Flow {
            spacing: 4
            Repeater {
                model: [{ day: "mon", name: qsTr("Mon") }, { day: "tue", name: qsTr("Tue") }, { day: "wed", name: qsTr("Wed") }, { day: "thu", name: qsTr("Thu") }, { day: "fri", name: qsTr("Fri") }, { day: "sat", name: qsTr("Sat") }, { day: "sun", name: qsTr("Sun") }]
                UCheck { required property var modelData; objectName: "day-" + modelData.day; text: modelData.name; on: part.text.split(" ").includes(modelData.day); onClicked: part.form.setDay(part.key, modelData.day, !on) }
            }
        }
    }
}
