pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Catalog

// Which software, for which machines, once or from now on. The button says how many machines it reaches.
USheet {
    id: sheet
    required property AssignForm form
    objectName: "assignSheet"
    title: qsTr("Assign software")
    width: Math.min(560, (T.Overlay.overlay?.width ?? 600) - 40)
    stays: true
    verb: form.verb
    ready: form.whyNot === ""
    why: form.whyNot
    onSubmitted: form.save()
    onClosed: form.close()
    Connections {
        target: sheet.form
        function onAsked(): void {
            fields.contentY = 0;
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    Flickable {
        id: fields
        width: parent.width
        height: Math.min(all.height, (T.Overlay.overlay?.height ?? 600) - 190)
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: fields.width - 12
            spacing: 10
            FormField {
                width: parent.width
                visible: sheet.form.collections.length > 1
                label: qsTr("What")
                USelect {
                    objectName: "assignCollection"
                    width: parent.width
                    model: sheet.form.collections
                    currentIndex: sheet.form.collection
                    Accessible.name: qsTr("What")
                    onActivated: index => sheet.form.collection = index
                }
            }
            PickList {
                objectName: "assignPackages"
                visible: sheet.form.collection === 0
                width: parent.width
                adds: false
                label: qsTr("Software")
                hint: sheet.form.packages.rows.count === 0 ? qsTr("The catalogue has none yet.") : ""
                model: sheet.form.packages
            }
            FormField {
                width: parent.width
                label: qsTr("For")
                Column {
                    width: parent.width
                    spacing: 6
                    UChoice {
                        objectName: "assignKind"
                        name: qsTr("For")
                        options: [qsTr("Chosen machines"), qsTr("All machines")]
                        current: sheet.form.kind - 1
                        onPicked: index => sheet.form.kind = index + 1
                    }
                    SelectorPicker {
                        objectName: "assignInclude"
                        visible: sheet.form.kind === AssignForm.Chosen
                        width: parent.width
                        name: qsTr("For")
                        model: sheet.form.include
                    }
                    UCheck {
                        objectName: "assignLeavesOut"
                        visible: sheet.form.kind !== AssignForm.Nobody
                        text: qsTr("Leave some out")
                        on: sheet.form.leavesOut
                        onClicked: sheet.form.leavesOut = !sheet.form.leavesOut
                    }
                    SelectorPicker {
                        objectName: "assignExcept"
                        visible: sheet.form.kind !== AssignForm.Nobody && sheet.form.leavesOut
                        width: parent.width
                        tall: 110
                        name: qsTr("But not")
                        model: sheet.form.except
                    }
                }
            }
            FormField {
                width: parent.width
                label: qsTr("When")
                Column {
                    width: parent.width
                    URadio {
                        objectName: "assignOnce"
                        width: parent.width
                        text: qsTr("Once, for current matches")
                        checked: !sheet.form.standing
                        onClicked: sheet.form.standing = false
                    }
                    URadio {
                        objectName: "assignStanding"
                        width: parent.width
                        text: qsTr("Also for machines that match later")
                        checked: sheet.form.standing
                        onClicked: sheet.form.standing = true
                    }
                    UCheck {
                        objectName: "assignRequired"
                        x: 20
                        width: parent.width - x
                        visible: sheet.form.standing
                        text: qsTr("Nobody at the machine can remove it")
                        info: qsTr("The software can't be removed in Updraft on that machine, and is installed again when it goes missing in some other way. An administrator of the machine can still remove it by hand.")
                        article: "assign-software"
                        on: sheet.form.required
                        onClicked: sheet.form.required = !sheet.form.required
                    }
                }
            }
        }
    }
    UText {
        objectName: "assignReach"
        width: parent.width
        visible: text !== ""
        text: sheet.form.reach
        font.weight: Font.DemiBold
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    UText {
        objectName: "assignUnsure"
        width: parent.width
        visible: text !== ""
        text: sheet.form.unsure
        color: Theme.muted
        font.pixelSize: Theme.small
    }
    UText {
        objectName: "assignRefused"
        width: parent.width
        visible: text !== ""
        text: sheet.form.refused
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
