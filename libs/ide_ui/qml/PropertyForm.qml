pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What can be said about the page and about the field that is picked on it.
Column {
    id: form
    required property PagesDesk pages
    readonly property FieldForm field: pages.field
    readonly property real room: width - 2 * Theme.pad
    signal canvasWanted
    function begin(): void {
        if (field.editable) {
            named.input.forceActiveFocus();
            named.input.selectAll();
        }
    }
    padding: Theme.pad
    spacing: 9
    Connections {
        target: form.pages
        function onFieldAdded(): void {
            Qt.callLater(form.begin);
        }
    }
    Keys.onEscapePressed: {
        field.revert();
        canvasWanted();
    }

    component Heading: UText {
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    component Line: FormField {
        id: line
        property int slot
        property alias value: edit.text
        property alias example: edit.placeholderText
        property alias input: edit
        property string info
        signal typed(string text)
        width: form.room
        problem: form.field.problems[slot]
        Item {
            width: parent.width
            height: edit.height
            UField {
                id: edit
                objectName: "field" + line.slot
                width: parent.width - (more.visible ? more.width + 2 : 0)
                wrong: line.problem !== ""
                Accessible.name: line.label
                Accessible.description: line.problem
                onTextEdited: line.typed(text)
                onEditingFinished: form.field.leave()
            }
            UInfo {
                id: more
                visible: line.info !== ""
                anchors.right: parent.right
                about: line.label.toLowerCase()
                words: line.info
            }
        }
    }

    Item {
        width: form.room
        height: add.height
        Heading {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Page")
        }
        UButton {
            id: add
            objectName: "addField"
            anchors.right: parent.right
            text: qsTr("Add field")
            menu: true
            enabled: form.pages.editable
            why: qsTr("Change this page in the script.")
            onClicked: kinds.popup(add, add.width - kinds.width, add.height + 4)
            UMenu {
                id: kinds
                UMenuItem {
                    objectName: "add-text"
                    text: qsTr("Text")
                    onTriggered: form.pages.addField("text")
                }
                UMenuItem {
                    objectName: "add-check"
                    text: qsTr("Checkbox")
                    onTriggered: form.pages.addField("check")
                }
                UMenuItem {
                    objectName: "add-dir"
                    text: qsTr("Folder")
                    onTriggered: form.pages.addField("dir")
                }
                UMenuItem {
                    objectName: "add-combo"
                    text: qsTr("Dropdown")
                    onTriggered: form.pages.addField("combo")
                }
                UMenuItem {
                    objectName: "add-radio"
                    text: qsTr("Choice")
                    onTriggered: form.pages.addField("radio")
                }
            }
        }
    }
    FormField {
        id: titled
        width: form.room
        label: qsTr("Title")
        problem: form.pages.titleProblem
        UField {
            objectName: "pageTitle"
            width: parent.width
            enabled: form.pages.editable
            text: form.pages.title
            wrong: titled.problem !== ""
            Accessible.name: qsTr("Page title")
            Accessible.description: titled.problem
            onTextEdited: form.pages.title = text
            onEditingFinished: form.pages.leaveTitle()
        }
    }
    UButton {
        objectName: "removePage"
        text: qsTr("Remove page")
        enabled: form.pages.editable
        why: qsTr("Change this page in the script.")
        onClicked: form.pages.removePage()
    }
    Rectangle {
        width: form.room
        height: 1
        color: Theme.line
    }

    Item {
        width: form.room
        height: Theme.control
        Heading {
            objectName: "kind"
            anchors.verticalCenter: parent.verticalCenter
            text: form.field.kind
        }
        Row {
            anchors.right: parent.right
            UButton {
                objectName: "up"
                kind: "quiet"
                text: qsTr("Up")
                Accessible.name: qsTr("Move field up")
                enabled: form.pages.whyNotUp === ""
                why: form.pages.whyNotUp
                onClicked: form.pages.moveBy(-1)
            }
            UButton {
                objectName: "down"
                kind: "quiet"
                text: qsTr("Down")
                Accessible.name: qsTr("Move field down")
                enabled: form.pages.whyNotDown === ""
                why: form.pages.whyNotDown
                onClicked: form.pages.moveBy(1)
            }
            UIconButton {
                objectName: "remove"
                glyph: UIcon.Cancel
                text: qsTr("Remove field")
                enabled: form.pages.whyNotRemove === ""
                why: form.pages.whyNotRemove
                onClicked: form.pages.remove()
            }
        }
    }
    UText {
        objectName: "said"
        width: form.room
        visible: text !== ""
        text: form.pages.said
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    UText {
        objectName: "byHand"
        width: form.room
        visible: !form.field.editable
        text: qsTr("This one can only be changed in the script.")
        color: Theme.muted
    }
    Column {
        visible: form.field.editable
        width: form.room
        spacing: 9
        Line {
            id: named
            label: qsTr("Label")
            slot: FieldForm.Label
            value: form.field.label
            onTyped: text => form.field.label = text
        }
        Line {
            label: qsTr("Variable")
            slot: FieldForm.Variable
            value: form.field.variable
            info: qsTr("The name your script uses for the answer: a field with the variable COLOR is $COLOR in the script. A checkbox is 1 or 0. Renaming it here renames it in the whole script.")
            onTyped: text => form.field.variable = text
        }
        FormField {
            id: several
            visible: form.field.isChoice
            width: form.room
            label: qsTr("Choices")
            hint: qsTr("One per line")
            problem: form.field.problems[FieldForm.Choices]
            UArea {
                objectName: "field" + FieldForm.Choices
                width: parent.width
                text: form.field.choices
                wrong: several.problem !== ""
                Accessible.name: qsTr("Choices, one per line")
                Accessible.description: several.problem
                onTextChanged: {
                    if (activeFocus) {
                        form.field.choices = text;
                    }
                }
                onActiveFocusChanged: {
                    if (!activeFocus) {
                        form.field.leave();
                    }
                }
            }
        }
        Line {
            visible: !form.field.isChoice && !form.field.isCheck
            label: qsTr("Default")
            slot: FieldForm.Standard
            value: form.field.standard
            onTyped: text => form.field.standard = text
        }
        FormField {
            visible: form.field.isChoice
            width: form.room
            label: qsTr("Default")
            USelect {
                objectName: "option"
                width: parent.width
                model: form.field.options
                currentIndex: form.field.option
                Accessible.name: qsTr("Default choice")
                onActivated: index => form.field.option = index
            }
        }
        UCheck {
            objectName: "ticked"
            visible: form.field.isCheck
            text: qsTr("Ticked at first")
            on: form.field.on
            onClicked: form.field.on = !form.field.on
        }
        UCheck {
            objectName: "required"
            text: qsTr("Required")
            on: form.field.required
            onClicked: form.field.required = !form.field.required
        }
        Line {
            visible: form.field.isText
            label: qsTr("Pattern")
            slot: FieldForm.Pattern
            value: form.field.pattern
            example: qsTr("Any text")
            info: qsTr("A regular expression the whole answer has to match, for example [A-Z0-9-]{10,} for a licence key. Write $ as $$.")
            onTyped: text => form.field.pattern = text
        }
        FormField {
            visible: form.field.conditions.length > 1
            width: form.room
            label: qsTr("Shown")
            USelect {
                objectName: "condition"
                width: parent.width
                model: form.field.conditions
                currentIndex: form.field.condition
                Accessible.name: qsTr("When it is shown")
                onActivated: index => form.field.condition = index
            }
        }
    }
}
