pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// One setting, with the control that fits it.
USheet {
    id: edit
    required property SettingForm form
    required property real most      // how wide and high it may be
    required property real tall
    objectName: "settingSheet"
    title: edit.form.title
    words: qsTr("For: %1").arg(edit.form.where)
    width: Math.min(560, edit.most)
    stays: true
    verb: edit.form.verb
    ready: edit.form.whyNot === ""
    why: edit.form.problem === "" ? edit.form.whyNot : ""
    first: ({
            [SettingForm.Text]: edit.form.known.length > 0 ? suggested : typed,
            [SettingForm.Secret]: secret,
            [SettingForm.Options]: choices.count > 0 ? choices.itemAt(0) : null
        })[edit.form.kind] ?? null
    onSubmitted: edit.form.save()
    onClosed: edit.form.close()
    Connections {
        target: edit.form
        function onAsked(): void {
            fields.contentY = 0;
            edit.open();
        }
        function onFinished(): void {
            edit.close();
        }
    }
    Flickable {
        id: fields
        width: parent.width
        height: Math.min(all.height, edit.tall)
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: fields.width - 12
            spacing: 10
            UText {
                width: parent.width
                visible: edit.form.byPerson
                text: qsTr("A person has to approve this one.")
                color: Theme.muted
            }
            Column {
                width: parent.width
                visible: edit.form.kind === SettingForm.Options
                Accessible.role: Accessible.Grouping
                Accessible.name: edit.form.title
                Repeater {
                    id: choices
                    model: edit.form.kind === SettingForm.Options ? edit.form.options : []
                    URadio {
                        required property int index
                        required property string modelData
                        objectName: "option" + index
                        width: all.width
                        text: modelData
                        checked: index === edit.form.option
                        onClicked: edit.form.option = index
                    }
                }
            }
            FormField {
                width: parent.width
                visible: edit.form.kind === SettingForm.Text
                problem: edit.form.problem
                hint: edit.form.hint
                Row {
                    id: line
                    width: parent.width
                    spacing: 8
                    readonly property real rest: width - (look.visible ? look.width + 8 : 0)
                    UField {
                        id: typed
                        objectName: "settingText"
                        visible: edit.form.known.length === 0
                        width: line.rest
                        text: edit.form.text
                        wrong: edit.form.problem !== ""
                        Accessible.name: edit.form.title
                        onTextEdited: edit.form.text = text
                    }
                    SuggestField {
                        id: suggested
                        objectName: "settingKnown"
                        visible: edit.form.known.length > 0
                        width: line.rest
                        options: edit.form.known
                        text: edit.form.text
                        wrong: edit.form.problem !== ""
                        name: edit.form.title
                        onEdited: text => edit.form.text = text
                    }
                    UButton {
                        id: look
                        objectName: "settingBrowse"
                        visible: edit.form.look !== SettingForm.Typed
                        text: qsTr("Choose…")
                        Accessible.name: qsTr("Choose: %1").arg(edit.form.title)
                        onClicked: edit.form.browse()
                    }
                }
            }
            FormField {
                width: parent.width
                visible: edit.form.kind === SettingForm.Secret
                problem: edit.form.problem
                hint: edit.form.set ? qsTr("Set. What you type takes its place.") : edit.form.hint
                UField {
                    id: secret
                    objectName: "settingSecret"
                    width: parent.width
                    echoMode: TextInput.Password
                    text: edit.form.kind === SettingForm.Secret ? edit.form.text : ""
                    wrong: edit.form.problem !== ""
                    Accessible.name: edit.form.title
                    onTextEdited: edit.form.text = text
                }
            }
            FormField {
                width: parent.width
                visible: edit.form.kind === SettingForm.File
                problem: edit.form.problem
                hint: edit.form.file !== "" ? edit.form.file : edit.form.set ? qsTr("Set. Another file takes its place.") : edit.form.hint
                UButton {
                    objectName: "settingFile"
                    text: qsTr("Choose file…")
                    Accessible.name: qsTr("Choose file: %1").arg(edit.form.title)
                    onClicked: edit.form.browse()
                }
            }
            PickList {
                objectName: "settingNames"
                visible: edit.form.kind === SettingForm.Names
                width: parent.width
                label: edit.form.title
                hint: edit.form.hint
                model: edit.form.names
            }
            Column {
                width: parent.width
                spacing: 4
                visible: edit.form.listed
                Rectangle {
                    width: parent.width
                    height: Math.max(Theme.row, Math.min(3 * Theme.row, entries.contentHeight)) + 2
                    color: Theme.page
                    border.width: entries.activeFocus ? 2 : 1
                    border.color: entries.activeFocus ? Theme.accent : Theme.line
                    UList {
                        id: entries
                        objectName: "entries"
                        anchors {
                            fill: parent
                            margins: 1
                        }
                        bottomMargin: 0
                        name: edit.form.title
                        model: edit.form.entries
                        chosen: edit.form.entry
                        onPicked: key => edit.form.choose(key)
                        delegate: UListRow {
                            required text
                            required line
                            required tone
                            objectName: "entry-" + key
                            selected: key === entries.chosen
                        }
                    }
                    UText {
                        visible: entries.count === 0
                        anchors.centerIn: parent
                        text: qsTr("Nothing yet")
                        color: Theme.muted
                    }
                }
                Row {
                    UButton {
                        objectName: "addEntry"
                        kind: "quiet"
                        text: qsTr("Add")
                        Accessible.name: qsTr("Add: %1").arg(edit.form.entryKind)
                        enabled: edit.form.whyNotAdd === ""
                        why: edit.form.whyNotAdd
                        onClicked: edit.form.add()
                    }
                    UButton {
                        objectName: "removeEntry"
                        kind: "quiet"
                        visible: entries.count > 0
                        text: qsTr("Remove")
                        Accessible.name: qsTr("Remove: %1").arg(edit.form.entryKind)
                        onClicked: edit.form.remove()
                    }
                }
            }
            Repeater {
                model: edit.form.kind === SettingForm.Parts ? edit.form.parts : null
                SettingPartField {
                    required label
                    required problem
                    required hint
                    width: all.width
                    form: edit.form
                }
            }
            UText {
                objectName: "settingKept"
                width: parent.width
                visible: text !== ""
                text: edit.form.kept
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            UText {
                objectName: "settingPath"
                width: parent.width
                text: qsTr("In agent.json: %1").arg(edit.form.path)
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
    }
    UText {
        objectName: "settingRefused"
        width: parent.width
        visible: text !== ""
        text: edit.form.refused
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
