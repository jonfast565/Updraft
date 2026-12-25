pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// What Settings asks: one value, for whom else, and what a person is about to sign.
Item {
    id: sheets
    required property MachineSettingsDesk desk
    readonly property SettingForm form: desk.form
    readonly property real most: (T.Overlay.overlay?.width ?? 600) - 40
    readonly property real tall: (T.Overlay.overlay?.height ?? 600) - 190
    USheet {
        id: edit
        objectName: "settingSheet"
        title: sheets.form.title
        words: qsTr("For: %1").arg(sheets.form.where)
        width: Math.min(560, sheets.most)
        stays: true
        verb: qsTr("Save")
        ready: sheets.form.whyNot === ""
        why: sheets.form.problem === "" ? sheets.form.whyNot : ""
        first: ({ [SettingForm.Text]: typed, [SettingForm.Options]: choices.count > 0 ? choices.itemAt(0) : null })[sheets.form.kind] ?? null
        onSubmitted: sheets.form.save()
        onClosed: sheets.form.close()
        Connections {
            target: sheets.form
            function onAsked(): void { fields.contentY = 0; edit.open(); }
            function onFinished(): void { edit.close(); }
        }
        Flickable {
            id: fields
            width: parent.width
            height: Math.min(all.height, sheets.tall)
            contentHeight: all.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: UScroll {}
            Column {
                id: all
                width: fields.width - 12
                spacing: 10
                UText { width: parent.width; visible: sheets.form.byPerson; text: qsTr("A person has to sign this one."); color: Theme.muted }
                Column {
                    width: parent.width
                    visible: sheets.form.kind === SettingForm.Options
                    Accessible.role: Accessible.Grouping
                    Accessible.name: sheets.form.title
                    Repeater {
                        id: choices
                        model: sheets.form.kind === SettingForm.Options ? sheets.form.options : []
                        URadio { required property int index; required property string modelData; objectName: "option" + index; width: all.width; text: modelData; checked: index === sheets.form.option; onClicked: sheets.form.option = index }
                    }
                }
                FormField {
                    width: parent.width
                    visible: sheets.form.kind === SettingForm.Text
                    problem: sheets.form.problem
                    hint: sheets.form.hint
                    UField { id: typed; objectName: "settingText"; width: parent.width; text: sheets.form.text; wrong: sheets.form.problem !== ""; Accessible.name: sheets.form.title; onTextEdited: sheets.form.text = text }
                }
                PickList { objectName: "settingNames"; visible: sheets.form.kind === SettingForm.Names; width: parent.width; label: sheets.form.title; hint: sheets.form.hint; model: sheets.form.names }
                Column {
                    width: parent.width
                    spacing: 4
                    visible: sheets.form.listed
                    Rectangle {
                        width: parent.width
                        height: Math.max(Theme.row, Math.min(3 * Theme.row, entries.contentHeight)) + 2
                        color: Theme.page
                        border.width: entries.activeFocus ? 2 : 1
                        border.color: entries.activeFocus ? Theme.accent : Theme.line
                        UList {
                            id: entries
                            objectName: "entries"
                            anchors { fill: parent; margins: 1 }
                            bottomMargin: 0
                            name: sheets.form.title
                            model: sheets.form.entries
                            chosen: sheets.form.entry
                            onPicked: key => sheets.form.choose(key)
                            delegate: UListRow { required text; required line; required tone; objectName: "entry-" + key; selected: key === entries.chosen }
                        }
                        UText { visible: entries.count === 0; anchors.centerIn: parent; text: qsTr("Nothing yet"); color: Theme.muted }
                    }
                    Row {
                        UButton { objectName: "addEntry"; kind: "quiet"; text: qsTr("Add"); Accessible.name: qsTr("Add: %1").arg(sheets.form.entryKind); enabled: sheets.form.whyNotAdd === ""; why: sheets.form.whyNotAdd; onClicked: sheets.form.add() }
                        UButton { objectName: "removeEntry"; kind: "quiet"; visible: entries.count > 0; text: qsTr("Remove"); Accessible.name: qsTr("Remove: %1").arg(sheets.form.entryKind); onClicked: sheets.form.remove() }
                    }
                }
                Repeater {
                    model: sheets.form.kind === SettingForm.Parts ? sheets.form.parts : null
                    SettingPartField { required label; required problem; required hint; width: all.width; form: sheets.form }
                }
                UText { objectName: "settingKept"; width: parent.width; visible: text !== ""; text: sheets.form.kept; color: Theme.muted; font.pixelSize: Theme.small }
                UText { objectName: "settingPath"; width: parent.width; text: qsTr("In agent.json: %1").arg(sheets.form.path); color: Theme.muted; font.pixelSize: Theme.small }
            }
        }
        UText { objectName: "settingRefused"; width: parent.width; visible: text !== ""; text: sheets.form.refused; color: Theme.tones[5]; Accessible.role: Accessible.AlertMessage; Accessible.name: text }
    }
    USheet {
        id: whom
        objectName: "placeSheet"
        title: qsTr("Settings for")
        width: Math.min(460, sheets.most)
        first: seek
        Connections { target: sheets.desk; function onOfferWanted(): void { whom.open(); } }
        UChoice { objectName: "placeKinds"; width: parent.width; name: qsTr("Kind"); options: [qsTr("Categories"), qsTr("Groups"), qsTr("Machines")]; current: sheets.desk.offerKind; onPicked: index => sheets.desk.offerKind = index }
        UField { id: seek; objectName: "placeSearch"; width: parent.width; placeholderText: qsTr("Search"); text: sheets.desk.offerSearch; Accessible.name: qsTr("Search"); onTextEdited: sheets.desk.offerSearch = text; Keys.onDownPressed: offers.forceActiveFocus(Qt.TabFocusReason) }
        Item {
            width: parent.width
            height: Math.min(260, sheets.tall - 40)
            ListView {
                id: offers
                objectName: "placeOffers"
                anchors.fill: parent
                clip: true
                activeFocusOnTab: true
                boundsBehavior: Flickable.StopAtBounds
                model: sheets.desk.offers
                Accessible.role: Accessible.List
                Accessible.name: qsTr("For whom")
                T.ScrollBar.vertical: UScroll {}
                function pick(key: string): void { whom.accept(); sheets.desk.place = key; }
                Keys.onReturnPressed: if (currentItem) pick((currentItem as UListRow).key)
                Keys.onEnterPressed: if (currentItem) pick((currentItem as UListRow).key)
                delegate: UListRow { required text; required line; required property int index; objectName: "offer-" + key; ring: offers.activeFocus; selected: offers.activeFocus && ListView.isCurrentItem; onClicked: offers.pick(key) }
            }
            UText { objectName: "noOffer"; width: parent.width; visible: text !== ""; text: sheets.desk.noOffer; color: Theme.muted }
        }
    }
    USheet {
        id: sign
        objectName: "signSettingsSheet"
        title: qsTr("Sign settings")
        words: qsTr("These can make a machine run a program, get software from somewhere else or give somebody administrator rights. Check them first.")
        width: Math.min(600, sheets.most)
        stays: true
        verb: qsTr("Sign")
        first: lines
        onSubmitted: sheets.desk.sign()
        onClosed: sheets.desk.dropSigning()
        Connections {
            target: sheets.desk
            function onSignWanted(): void { sign.open(); }
            function onSignDone(): void { sign.close(); }
        }
        ListView {
            id: lines
            objectName: "toSign"
            width: parent.width
            height: Math.min(contentHeight, sheets.tall - 30)
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: true
            boundsBehavior: Flickable.StopAtBounds
            model: sheets.desk.signing
            Accessible.role: Accessible.List
            Accessible.name: qsTr("What you would sign")
            T.ScrollBar.vertical: UScroll {}
            delegate: Item {
                id: one
                required property string text
                required property string value
                required property string line
                width: ListView.view.width
                height: said.height + 13
                Accessible.role: Accessible.ListItem
                Accessible.name: [text, value, line].filter(s => s !== "").join(", ")
                Column {
                    id: said
                    y: 6
                    width: parent.width - 12
                    UText { width: parent.width; text: one.line === "" ? one.text : qsTr("%1 (%2)").arg(one.text).arg(one.line); font.weight: Font.DemiBold; Accessible.ignored: true }
                    UText { width: parent.width; text: one.value; font.family: Theme.mono; font.pixelSize: Theme.small; wrapMode: Text.WrapAtWordBoundaryOrAnywhere; Accessible.ignored: true }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
            }
        }
    }
}
