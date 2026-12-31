pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Code
import Updraft.Fleet.Forms

// A rule as fields or as text, and what fixes the machines that fail it.
USheet {
    id: sheet
    required property RuleForm form
    readonly property int most: (T.Overlay.overlay?.height ?? 720) - 210
    objectName: "ruleSheet"
    title: form.existing ? qsTr("Edit rule") : qsTr("Add rule")
    width: Math.min(620, (T.Overlay.overlay?.width ?? 660) - 40)
    stays: true
    verb: qsTr("Save")
    ready: form.whyNot === ""
    why: form.whyNot
    first: named
    onSubmitted: form.save()
    onClosed: form.close()
    Connections {
        target: sheet.form
        function onAsked(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
        function onFixReplaced(): void {
            sheet.form.showFix(script.script);
        }
    }
    UChoice {
        objectName: "rulePages"
        name: qsTr("Rule as")
        options: [qsTr("Form"), qsTr("Text"), qsTr("Fix")]
        current: sheet.form.page
        onPicked: index => sheet.form.page = index
    }
    UText {
        objectName: "pageProblem"
        width: parent.width
        visible: text !== ""
        text: sheet.form.pageProblem
        color: Theme.tones[4]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    Flickable {
        width: parent.width
        height: Math.min(contentHeight, sheet.most)
        contentHeight: pages.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: pages
            width: parent.width - 2
            Column {
                visible: sheet.form.page === RuleForm.Fields
                width: parent.width
                spacing: 8
                Row {
                    width: parent.width
                    spacing: 12
                    FormField {
                        width: (parent.width - 12) * 0.62
                        label: qsTr("Name")
                        problem: sheet.form.titleProblem
                        UField {
                            id: named
                            objectName: "ruleTitle"
                            width: parent.width
                            text: sheet.form.title
                            placeholderText: qsTr("At least 10 GB free")
                            wrong: sheet.form.titleProblem !== ""
                            Accessible.name: qsTr("Rule name")
                            onTextEdited: sheet.form.title = text
                        }
                    }
                    FormField {
                        width: (parent.width - 12) * 0.38
                        label: qsTr("Id")
                        problem: sheet.form.idProblem
                        hint: sheet.form.existing ? qsTr("Stays as it is.") : ""
                        UField {
                            objectName: "ruleId"
                            width: parent.width
                            enabled: !sheet.form.existing
                            text: sheet.form.id
                            placeholderText: "disk-space"
                            color: enabled ? Theme.ink : Theme.muted
                            wrong: sheet.form.idProblem !== ""
                            Accessible.name: qsTr("Rule id")
                            onTextEdited: sheet.form.id = text
                        }
                    }
                }
                FormField {
                    width: parent.width
                    label: qsTr("A machine passes when")
                    problem: sheet.form.factProblem
                    hint: sheet.form.factAbout
                    SuggestField {
                        objectName: "fact"
                        width: parent.width
                        name: qsTr("Fact to check")
                        placeholder: qsTr("Choose a fact")
                        options: sheet.form.facts
                        text: sheet.form.fact
                        wrong: sheet.form.factProblem !== ""
                        onEdited: text => sheet.form.fact = text
                    }
                }
                FormField {
                    width: parent.width
                    problem: sheet.form.valueProblem
                    Row {
                        width: parent.width
                        spacing: 8
                        USelect {
                            id: how
                            objectName: "op"
                            width: sheet.form.takesValue ? 200 : parent.width
                            model: sheet.form.ops
                            currentIndex: sheet.form.op
                            Accessible.name: qsTr("Operator")
                            onActivated: index => sheet.form.op = index
                        }
                        USelect {
                            objectName: "fixedValue"
                            visible: sheet.form.takesValue && sheet.form.fixedValues
                            width: parent.width - how.width - 8
                            model: sheet.form.values
                            currentIndex: sheet.form.values.indexOf(sheet.form.value)
                            Accessible.name: qsTr("Value")
                            onActivated: index => sheet.form.value = sheet.form.values[index]
                        }
                        SuggestField {
                            objectName: "value"
                            visible: sheet.form.takesValue && !sheet.form.fixedValues
                            width: parent.width - how.width - 8 - (measure.visible ? measure.width + 8 : 0)
                            name: qsTr("Value")
                            placeholder: qsTr("Value")
                            options: sheet.form.values
                            text: sheet.form.value
                            wrong: sheet.form.valueProblem !== ""
                            onEdited: text => sheet.form.value = text
                        }
                        UText {
                            id: measure
                            objectName: "unit"
                            visible: sheet.form.takesValue && text !== ""
                            height: Theme.control
                            verticalAlignment: Text.AlignVCenter
                            text: sheet.form.unit
                            color: Theme.muted
                        }
                    }
                }
                FormField {
                    width: parent.width
                    label: qsTr("Applies to")
                    USelect {
                        objectName: "ruleGroup"
                        width: parent.width
                        model: sheet.form.groups
                        currentIndex: sheet.form.group
                        Accessible.name: qsTr("Applies to")
                        onActivated: index => sheet.form.group = index
                    }
                }
            }
            FormField {
                visible: sheet.form.page === RuleForm.Text
                width: parent.width
                problem: sheet.form.textProblem
                hint: qsTr("Ctrl+Space completes.")
                RulePad {
                    objectName: "rulePad"
                    width: parent.width
                    height: 220
                    text: sheet.form.text
                    wrong: sheet.form.textProblem !== ""
                    onTextChanged: sheet.form.text = text
                }
            }
            Column {
                visible: sheet.form.page !== RuleForm.Fix
                width: parent.width
                topPadding: 8
                spacing: 4
                Row {
                    spacing: 4
                    UCheck {
                        objectName: "ruleShown"
                        text: qsTr("Show on the computer")
                        on: sheet.form.shown
                        onClicked: sheet.form.shown = !sheet.form.shown
                    }
                    UInfo {
                        about: qsTr("showing it")
                        article: "compliance-rules"
                        words: qsTr("Whoever sits at a computer that fails this rule sees its name and your advice in Updraft there, from its next report on.")
                    }
                }
                FormField {
                    visible: sheet.form.shown
                    width: parent.width
                    label: qsTr("What to do there")
                    problem: sheet.form.adviceProblem
                    UField {
                        objectName: "ruleAdvice"
                        width: parent.width
                        text: sheet.form.advice
                        placeholderText: qsTr("Empty the bin.")
                        wrong: sheet.form.adviceProblem !== ""
                        Accessible.name: qsTr("What to do there")
                        onTextEdited: sheet.form.advice = text
                    }
                }
            }
            Column {
                visible: sheet.form.page === RuleForm.Fix
                width: parent.width
                spacing: 8
                Row {
                    width: parent.width
                    spacing: 4
                    USelect {
                        objectName: "fixKind"
                        width: parent.width - legend.width - 4
                        enabled: !sheet.form.fixKept
                        model: sheet.form.fixes
                        currentIndex: sheet.form.fix
                        Accessible.name: qsTr("Kind of fix")
                        onActivated: index => sheet.form.fix = index
                    }
                    UInfo {
                        id: legend
                        about: qsTr("the fix")
                        article: "compliance-rules"
                        words: qsTr("“Run fix…” opens this for the machines that fail the rule: a script, or an operation on their packages, which each owner has to allow (os_packages, os_updates). It runs only after you read and approve it, each time. The server stores it as plain text, so keep passwords out of it.")
                    }
                }
                FormField {
                    visible: sheet.form.fixLanguage !== "" && !sheet.form.fixKept
                    width: parent.width
                    problem: sheet.form.fixProblem
                    hint: qsTr("Empty: no fix.")
                    Rectangle {
                        width: parent.width
                        height: 220
                        color: "transparent"
                        border {
                            width: 1
                            color: script.activeFocus ? Theme.accent : Theme.edge
                        }
                        ScriptPad {
                            id: script
                            objectName: "fixPad"
                            anchors {
                                fill: parent
                                margins: 1
                            }
                            interpreter: sheet.form.fixLanguage
                            area.onTextChanged: sheet.form.readFix(script.script)
                        }
                    }
                }
                PickList {
                    objectName: "fixPackages"
                    visible: sheet.form.fixTakesNames && !sheet.form.fixKept
                    width: parent.width
                    label: qsTr("Software")
                    hint: sheet.form.fixHint
                    model: sheet.form.packages
                }
                UText {
                    objectName: "fixProblem"
                    width: parent.width
                    visible: text !== "" && (sheet.form.fixKept || sheet.form.fixLanguage === "")
                    text: sheet.form.fixProblem
                    color: Theme.tones[5]
                    font.pixelSize: Theme.small
                }
            }
        }
    }
}
