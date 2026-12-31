pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms
import Updraft.Fleet.Sessions

// The fields of the chosen step, and only its own.
Item {
    id: editor
    required property MacroForm form
    readonly property bool keyed: form.kind === MacroForm.Key || form.kind === MacroForm.Press || form.kind === MacroForm.Release
    visible: form.kind >= 0
    height: visible ? all.height + 20 : 0
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    Column {
        id: all
        x: Theme.pad
        y: 10
        width: parent.width - 2 * x
        spacing: 8
        FormField {
            visible: editor.form.kind === MacroForm.Click
            width: parent.width
            label: qsTr("Button")
            USelect {
                objectName: "stepButton"
                width: 140
                model: editor.form.buttons
                currentIndex: editor.form.button
                Accessible.name: qsTr("Mouse button")
                onActivated: index => editor.form.setButton(index)
            }
        }
        Flow {
            width: parent.width
            spacing: 12
            visible: editor.form.numbers.count > 0
            Repeater {
                model: editor.form.numbers
                FormField {
                    id: number
                    required property string key
                    required label
                    required problem
                    required property string unit
                    required property string text
                    width: (all.width - 12) / 2
                    Row {
                        width: parent.width
                        spacing: 6
                        UField {
                            objectName: "number-" + number.key
                            width: parent.width - 42
                            text: number.text
                            wrong: number.problem !== ""
                            Accessible.name: number.unit !== "" ? qsTr("%1, %2").arg(number.label).arg(number.unit) : number.label
                            onTextEdited: editor.form.setNumber(number.key, text)
                        }
                        UText {
                            width: 36
                            height: Theme.control
                            verticalAlignment: Text.AlignVCenter
                            text: number.unit
                            color: Theme.muted
                            wrapMode: Text.NoWrap
                        }
                    }
                }
            }
        }
        FormField {
            visible: editor.form.kind === MacroForm.Text
            width: parent.width
            label: qsTr("Text to type")
            problem: editor.form.textProblem
            UArea {
                objectName: "stepText"
                width: parent.width
                text: editor.form.text
                wrong: editor.form.textProblem !== ""
                Accessible.name: qsTr("Text to type")
                onTextChanged: {
                    if (activeFocus) {
                        editor.form.setText(text);
                    }
                }
            }
        }
        FormField {
            visible: editor.keyed
            width: parent.width
            label: qsTr("Key")
            problem: editor.form.keyProblem
            Column {
                width: parent.width
                spacing: 6
                Row {
                    width: parent.width
                    spacing: 8
                    USelect {
                        objectName: "stepKey"
                        width: parent.width - hear.width - 8
                        model: editor.form.keys
                        currentIndex: editor.form.keyAt
                        displayText: currentIndex < 0 ? qsTr("Choose") : currentText
                        Accessible.name: qsTr("Key")
                        onActivated: index => editor.form.setKey(index)
                    }
                    UButton {
                        id: hear
                        objectName: "hearKey"
                        text: recorder.listening ? qsTr("Press it now") : qsTr("Record key")
                        Accessible.name: qsTr("Record the key by pressing it")
                        onClicked: recorder.listening = true
                    }
                }
                Flow {
                    visible: editor.form.kind === MacroForm.Key
                    width: parent.width
                    spacing: 4
                    Repeater {
                        model: editor.form.modifiers
                        UCheck {
                            required property string modelData
                            required property int index
                            objectName: "modifier" + index
                            text: modelData
                            on: editor.form.held.includes(index)
                            onClicked: editor.form.toggleModifier(index)
                        }
                    }
                }
            }
        }
    }
    KeyRecorder {
        id: recorder
        objectName: "keyRecorder"
        onHeard: combo => {
            editor.form.record(combo);
            hear.forceActiveFocus(Qt.OtherFocusReason);
        }
    }
}
