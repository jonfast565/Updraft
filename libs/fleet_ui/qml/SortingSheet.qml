pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Catalog

// One category, collection or smart group: only the fields it has.
USheet {
    id: sheet
    required property SortingForm form
    objectName: "sortingSheet"
    title: form.title
    width: Math.min(520, (T.Overlay.overlay?.width ?? 560) - 40)
    stays: true
    verb: form.verb
    ready: form.whyNot === ""
    why: form.whyNot
    first: named
    onSubmitted: form.save()
    onClosed: form.close()
    Connections {
        target: sheet.form
        function onAsked(): void {
            typed.text = "";
            condition.text = sheet.form.where;
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Name")
        problem: sheet.form.nameProblem
        UField {
            id: named
            objectName: "sortingTitle"
            width: parent.width
            text: sheet.form.name
            wrong: sheet.form.nameProblem !== ""
            Accessible.name: qsTr("Name")
            onTextEdited: sheet.form.name = text
        }
    }
    FormField {
        visible: sheet.form.kind === SortingForm.Software
        width: parent.width
        label: qsTr("Under")
        problem: sheet.form.parentProblem
        USelect {
            objectName: "under"
            width: parent.width
            model: sheet.form.parents
            currentIndex: sheet.form.parent
            Accessible.name: qsTr("Under")
            onActivated: index => sheet.form.parent = index
        }
    }
    FormField {
        visible: sheet.form.kind === SortingForm.Collection
        width: parent.width
        label: qsTr("Summary")
        problem: sheet.form.summaryProblem
        UField {
            objectName: "sortingSummary"
            width: parent.width
            text: sheet.form.summary
            placeholderText: qsTr("What it is for, in one line")
            wrong: sheet.form.summaryProblem !== ""
            Accessible.name: qsTr("Summary")
            onTextEdited: sheet.form.summary = text
        }
    }
    PickList {
        objectName: "sortingPackages"
        visible: sheet.form.kind === SortingForm.Collection
        width: parent.width
        adds: false
        label: qsTr("Packages")
        hint: sheet.form.packages.rows.count === 0 ? qsTr("The catalogue has none yet.") : ""
        model: sheet.form.packages
    }
    FormField {
        visible: sheet.form.kind === SortingForm.Machines
        width: parent.width
        label: qsTr("Values")
        problem: sheet.visible ? sheet.form.valueProblem(typed.text) : ""
        info: qsTr("A machine has one value of a category at most, such as Kiosk or Front desk for the category Role. Choosing another one replaces it. Settings and software can be given to all machines with a value.")
        article: "group-machines"
        Column {
            width: parent.width
            spacing: 4
            ListView {
                objectName: "sortingValues"
                width: parent.width
                height: Math.min(contentHeight, 168)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: sheet.form.values
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Values")
                T.ScrollBar.vertical: UScroll {}
                delegate: Item {
                    id: value
                    required property string key
                    required property string name
                    required property string note
                    required property string whyNot
                    width: ListView.view.width
                    height: Theme.control + 4
                    UField {
                        objectName: "value:" + value.key
                        width: parent.width - 140
                        text: value.name
                        Accessible.name: qsTr("Name of %1").arg(value.name)
                        onTextEdited: sheet.form.renameValue(value.key, text)
                    }
                    UText {
                        anchors {
                            right: off.left
                            rightMargin: 4
                        }
                        height: Theme.control
                        verticalAlignment: Text.AlignVCenter
                        text: value.note
                        color: Theme.muted
                        font.pixelSize: Theme.small
                    }
                    UIconButton {
                        id: off
                        objectName: "removeValue:" + value.key
                        anchors {
                            right: parent.right
                            rightMargin: 10
                        }
                        glyph: UIcon.Cancel
                        enabled: value.whyNot === ""
                        text: value.whyNot === "" ? qsTr("Remove %1").arg(value.name) : value.whyNot
                        onClicked: sheet.form.removeValue(value.key)
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 8
                UField {
                    id: typed
                    objectName: "newValue"
                    width: parent.width - add.width - 8
                    placeholderText: qsTr("Another value")
                    Accessible.name: qsTr("Another value")
                    onAccepted: add.clicked()
                }
                UButton {
                    id: add
                    objectName: "addValue"
                    text: qsTr("Add")
                    Accessible.name: qsTr("Add the value")
                    enabled: typed.text.trim() !== "" && sheet.form.valueProblem(typed.text) === ""
                    onClicked: {
                        if (sheet.form.addValue(typed.text)) {
                            typed.text = "";
                        }
                    }
                }
            }
        }
    }
    FormField {
        visible: sheet.form.kind === SortingForm.Machines && loose.count > 0
        width: parent.width
        label: qsTr("Tags that look like a value")
        info: qsTr("These tags are written like values of this category, but it has no such value yet. If you take one over, it becomes a value, and the machines with that tag get the settings and software of it.")
        article: "group-machines"
        Flow {
            width: parent.width
            spacing: 4
            Repeater {
                id: loose
                model: sheet.form.loose
                UChip {
                    required property var modelData
                    objectName: "loose:" + modelData.id
                    text: modelData.text
                    glyph: UIcon.None
                    hint: qsTr("Take over")
                    onClicked: sheet.form.takeLoose(modelData.id)
                }
            }
        }
    }
    FormField {
        visible: sheet.form.kind === SortingForm.Smart
        width: parent.width
        label: qsTr("Machines for which this holds")
        problem: sheet.form.whereProblem
        hint: qsTr("Such as disk.free < 10 GB")
        info: qsTr("A condition as in a compliance rule. Machines belong to the group while it holds, and leave by themselves. Press Ctrl+Space for what can be asked for. Join conditions with and, or, not.")
        article: "compliance-rules"
        RulePad {
            id: condition
            objectName: "sortingCondition"
            width: parent.width
            height: 96
            onlyCondition: true
            wrong: sheet.form.whereProblem !== ""
            onTextChanged: sheet.form.where = text
        }
    }
    UText {
        objectName: "sortingRefused"
        width: parent.width
        visible: text !== ""
        text: sheet.form.refused
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
