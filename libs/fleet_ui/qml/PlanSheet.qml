pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Forms

// A staged rollout: what goes out, and to whom first.
USheet {
    id: sheet
    required property PlanForm form
    readonly property int most: (T.Overlay.overlay?.height ?? 720) - 150
    readonly property bool byVersion: form.fixed === "" && form.what === PlanForm.Version
    readonly property bool byScript: form.fixed === "" && form.what === PlanForm.Script
    objectName: "planSheet"
    title: form.title
    width: Math.min(640, (T.Overlay.overlay?.width ?? 680) - 40)
    stays: true
    verb: qsTr("Save")
    ready: form.whyNot === ""
    why: form.whyNot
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
    }
    Flickable {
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
                objectName: "fixed"
                visible: text !== ""
                width: parent.width
                text: sheet.form.fixed
                font.weight: Font.DemiBold
            }
            UChoice {
                objectName: "what"
                visible: sheet.form.fixed === ""
                name: qsTr("What goes out")
                options: [qsTr("A version"), qsTr("A script")]
                current: sheet.form.what
                onPicked: index => sheet.form.what = index
            }
            FormField {
                visible: sheet.byVersion
                width: parent.width
                label: qsTr("Policy file")
                problem: sheet.form.policyProblem
                Row {
                    width: parent.width
                    spacing: 8
                    UText {
                        objectName: "policy"
                        width: parent.width - pick.width - 8
                        height: Theme.control
                        verticalAlignment: Text.AlignVCenter
                        text: sheet.form.policy !== "" ? sheet.form.policy : qsTr("None chosen")
                        color: sheet.form.policy !== "" ? Theme.ink : Theme.muted
                        elide: Text.ElideMiddle
                        wrapMode: Text.NoWrap
                    }
                    UButton {
                        id: pick
                        objectName: "choosePolicy"
                        text: qsTr("Choose file…")
                        Accessible.name: qsTr("Choose the policy file")
                        onClicked: sheet.form.choosePolicy()
                    }
                }
            }
            Row {
                visible: sheet.byVersion
                width: parent.width
                spacing: 12
                FormField {
                    width: (parent.width - 24) * 0.4
                    label: qsTr("Product")
                    USelect {
                        objectName: "planProduct"
                        width: parent.width
                        model: sheet.form.products
                        currentIndex: sheet.form.products.indexOf(sheet.form.product)
                        displayText: currentIndex < 0 ? qsTr("Choose") : currentText
                        Accessible.name: qsTr("Product")
                        onActivated: sheet.form.product = currentText
                    }
                }
                FormField {
                    width: (parent.width - 24) * 0.3
                    label: qsTr("Version")
                    problem: sheet.form.versionProblem
                    SuggestField {
                        objectName: "planVersion"
                        width: parent.width
                        name: qsTr("Version")
                        placeholder: "2.1.0"
                        options: sheet.form.versions
                        text: sheet.form.version
                        wrong: sheet.form.versionProblem !== ""
                        onEdited: text => sheet.form.version = text
                    }
                }
                FormField {
                    width: (parent.width - 24) * 0.3
                    label: qsTr("Channel")
                    USelect {
                        objectName: "planChannel"
                        width: parent.width
                        model: sheet.form.channels
                        currentIndex: sheet.form.channels.indexOf(sheet.form.channel)
                        Accessible.name: qsTr("Channel")
                        onActivated: sheet.form.channel = currentText
                    }
                }
            }
            FormField {
                visible: sheet.byScript
                width: parent.width
                label: qsTr("Script")
                problem: sheet.form.scriptProblem
                Row {
                    width: parent.width
                    spacing: 8
                    UText {
                        objectName: "planScript"
                        width: parent.width - pickScript.width - 8
                        height: Theme.control
                        verticalAlignment: Text.AlignVCenter
                        text: sheet.form.script !== "" ? sheet.form.script : qsTr("None chosen")
                        color: sheet.form.script !== "" ? Theme.ink : Theme.muted
                        elide: Text.ElideMiddle
                        wrapMode: Text.NoWrap
                    }
                    UButton {
                        id: pickScript
                        objectName: "chooseScript"
                        text: qsTr("Choose file…")
                        Accessible.name: qsTr("Choose the script file")
                        onClicked: sheet.form.chooseScript()
                    }
                }
            }
            Row {
                visible: sheet.byScript
                width: parent.width
                spacing: 12
                FormField {
                    width: 160
                    label: qsTr("Language")
                    USelect {
                        objectName: "planLanguage"
                        width: parent.width
                        model: sheet.form.languages
                        currentIndex: sheet.form.language
                        Accessible.name: qsTr("Language")
                        onActivated: index => sheet.form.language = index
                    }
                }
                FormField {
                    width: parent.width - 172
                    label: qsTr("Arguments")
                    problem: sheet.form.argumentsProblem
                    UField {
                        objectName: "planArguments"
                        width: parent.width
                        text: sheet.form.arguments
                        placeholderText: qsTr("None")
                        wrong: sheet.form.argumentsProblem !== ""
                        Accessible.name: qsTr("Arguments")
                        onTextEdited: sheet.form.arguments = text
                    }
                }
            }
            FormField {
                width: parent.width
                label: qsTr("Name")
                problem: sheet.form.nameProblem
                UField {
                    objectName: "planName"
                    width: parent.width
                    text: sheet.form.name
                    placeholderText: sheet.form.usualName
                    wrong: sheet.form.nameProblem !== ""
                    Accessible.name: qsTr("Name")
                    onTextEdited: sheet.form.name = text
                }
            }
            Column {
                width: parent.width
                Repeater {
                    model: sheet.form.rings
                    RingEntry {
                        width: all.width
                        form: sheet.form
                    }
                }
            }
            UButton {
                objectName: "addRing"
                x: -7
                kind: "quiet"
                text: qsTr("Add ring")
                enabled: sheet.form.mayAdd
                why: qsTr("At most 10 rings.")
                onClicked: sheet.form.addRing()
            }
            Repeater {
                model: sheet.form.cautions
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
                        x: 24
                        width: parent.width - x
                        text: line.modelData
                    }
                }
            }
        }
    }
}
