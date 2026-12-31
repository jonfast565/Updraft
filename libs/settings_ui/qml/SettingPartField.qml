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
    required property bool file
    Loader {
        width: parent.width
        sourceComponent: part.kind === SettingForm.PartChoice ? choice : part.kind === SettingForm.PartDays ? days : part.kind === SettingForm.PartLines ? lines : part.kind === SettingForm.PartBlock ? block : part.kind === SettingForm.PartSecret ? secret : part.file ? chosen : part.options.length > 0 ? known : line
    }
    Component {
        id: line
        UField {
            objectName: "part-" + part.key
            text: part.text
            wrong: part.problem !== ""
            Accessible.name: part.label
            onTextEdited: part.form.setPart(part.key, text)
        }
    }
    Component {
        id: secret
        UField {
            objectName: "part-" + part.key
            echoMode: TextInput.Password
            text: part.text
            wrong: part.problem !== ""
            Accessible.name: part.label
            onTextEdited: part.form.setPart(part.key, text)
        }
    }
    Component {
        id: chosen
        Row {
            spacing: 8
            UField {
                objectName: "part-" + part.key
                width: parent.width - look.width - 8
                text: part.text
                wrong: part.problem !== ""
                Accessible.name: part.label
                onTextEdited: part.form.setPart(part.key, text)
            }
            UButton {
                id: look
                objectName: "browse-" + part.key
                text: qsTr("Choose…")
                Accessible.name: qsTr("Choose: %1").arg(part.label)
                onClicked: part.form.browsePart(part.key)
            }
        }
    }
    Component {
        id: known
        SuggestField {
            objectName: "part-" + part.key
            options: part.options
            text: part.text
            wrong: part.problem !== ""
            name: part.label
            onEdited: text => part.form.setPart(part.key, text)
        }
    }
    Component {
        id: lines
        UArea {
            objectName: "part-" + part.key
            text: part.text
            wrong: part.problem !== ""
            Accessible.name: part.label
            onTextChanged: {
                if (activeFocus) {
                    part.form.setPart(part.key, text);
                }
            }
        }
    }
    Component {
        id: block
        Column {
            spacing: 6
            UArea {
                objectName: "part-" + part.key
                width: parent.width
                text: part.text
                wrong: part.problem !== ""
                Accessible.name: part.label
                onTextChanged: {
                    if (activeFocus) {
                        part.form.setPart(part.key, text);
                    }
                }
            }
            UButton {
                objectName: "load-" + part.key
                text: qsTr("Load from file…")
                Accessible.name: qsTr("Load from file: %1").arg(part.label)
                onClicked: part.form.loadPart(part.key)
            }
        }
    }
    Component {
        id: choice
        USelect {
            objectName: "part-" + part.key
            model: part.options
            currentIndex: part.option
            Accessible.name: part.label
            onActivated: index => part.form.setPart(part.key, String(index))
        }
    }
    Component {
        id: days
        Flow {
            spacing: 4
            Repeater {
                model: [
                    {
                        day: "mon",
                        name: qsTr("Mon")
                    },
                    {
                        day: "tue",
                        name: qsTr("Tue")
                    },
                    {
                        day: "wed",
                        name: qsTr("Wed")
                    },
                    {
                        day: "thu",
                        name: qsTr("Thu")
                    },
                    {
                        day: "fri",
                        name: qsTr("Fri")
                    },
                    {
                        day: "sat",
                        name: qsTr("Sat")
                    },
                    {
                        day: "sun",
                        name: qsTr("Sun")
                    }
                ]
                UCheck {
                    required property var modelData
                    objectName: "day-" + modelData.day
                    text: modelData.name
                    on: part.text.split(" ").includes(modelData.day)
                    onClicked: part.form.setDay(part.key, modelData.day, !on)
                }
            }
        }
    }
}
