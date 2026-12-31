pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Settings
import Updraft.Style

// What the updater on this computer may and does: every setting, who decided it, and changing it.
FocusScope {
    id: page
    required property SettingsDesk desk
    required property KeepUpdatedDesk keep
    readonly property bool offers: desk.state === SettingsDesk.Off && keep.offered
    readonly property bool there: desk.state === SettingsDesk.Filled || desk.state === SettingsDesk.Empty || desk.state === SettingsDesk.NoMatch
    function find(): void {
        seek.forceActiveFocus(Qt.ShortcutFocusReason);
        seek.selectAll();
    }
    Column {
        id: head
        width: parent.width
        UBanner {
            objectName: "settingsSaid"
            width: parent.width
            text: page.desk.said
            tone: page.desk.saidTone
            onDismissed: page.desk.dismiss()
        }
        Flow {
            x: Theme.pad
            width: parent.width - 2 * x
            topPadding: 8
            bottomPadding: 4
            spacing: 8
            UText {
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                rightPadding: 8
                text: qsTr("Settings")
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
            }
            USelect {
                objectName: "settingsAgent"
                visible: page.desk.agents.length > 1
                width: 150
                model: page.desk.agents
                currentIndex: page.desk.agent
                Accessible.name: qsTr("Whose settings")
                onActivated: index => page.desk.agent = index
            }
            UField {
                id: seek
                objectName: "settingSearch"
                visible: page.there
                width: 180
                placeholderText: qsTr("Search")
                text: page.desk.search
                Accessible.name: qsTr("Search settings")
                onTextEdited: page.desk.search = text
                Keys.onEscapePressed: page.desk.search = ""
                Keys.onDownPressed: list.forceActiveFocus(Qt.TabFocusReason)
            }
            UButton {
                objectName: "joinFleet"
                visible: page.desk.whyNotJoin === ""
                text: qsTr("Join a fleet…")
                onClicked: page.desk.beginJoin()
            }
            UInfo {
                about: qsTr("settings")
                article: "settings-here"
                words: qsTr("Anybody at this computer can look. Saving needs an administrator, unless the updater is only yours. What the fleet sets can be kept as this computer has it; the people who look after it see that.")
            }
        }
        UChoice {
            objectName: "settingsFilter"
            visible: page.there
            x: Theme.pad
            width: parent.width - 2 * x
            part: "filter"
            name: qsTr("Show")
            options: [qsTr("All"), qsTr("Set here"), qsTr("From the fleet"), qsTr("Kept here")]
            current: page.desk.filter
            onPicked: index => page.desk.filter = index
        }
    }
    UList {
        id: list
        objectName: "settings"
        anchors {
            top: head.bottom
            bottom: foot.top
            left: parent.left
            right: parent.right
        }
        visible: page.desk.state === SettingsDesk.Filled
        name: qsTr("Settings")
        model: page.desk.rows
        chosen: page.desk.chosen
        onPicked: key => page.desk.chosen = key
        Keys.onReturnPressed: page.desk.change()
        Keys.onEnterPressed: page.desk.change()
        section.property: "group"
        section.delegate: GroupHeading {
            required property string section
            text: section
        }
        delegate: SettingLine {
            objectName: "setting-" + key
            desk: page.desk
            selected: key === page.desk.chosen
            onOpened: page.desk.change()
        }
    }
    UEmpty {
        objectName: "settingsEmpty"
        anchors.fill: list
        visible: !list.visible
        glyph: page.desk.state === SettingsDesk.Failed || page.desk.state === SettingsDesk.Off ? UIcon.Alert : page.desk.state === SettingsDesk.NoMatch ? UIcon.Search : UIcon.Settings
        title: ({
                [SettingsDesk.Off]: qsTr("The updater is not running"),
                [SettingsDesk.Loading]: qsTr("Loading"),
                [SettingsDesk.Failed]: qsTr("The settings can’t be read"),
                [SettingsDesk.NoMatch]: qsTr("Nothing found"),
                [SettingsDesk.Empty]: qsTr("No setting is like that")
            })[page.desk.state] ?? ""
        text: page.desk.state === SettingsDesk.Failed ? page.desk.problem : page.desk.state === SettingsDesk.Off ? qsTr("Its settings show here once it does.") : ""
        action: page.desk.state === SettingsDesk.NoMatch ? qsTr("Clear the search") : page.desk.state === SettingsDesk.Failed ? qsTr("Try again") : page.offers ? qsTr("Keep Updraft up to date…") : ""
        onTriggered: {
            if (page.offers) {
                page.keep.begin();
            } else if (page.desk.state === SettingsDesk.NoMatch) {
                page.desk.search = "";
            } else {
                page.desk.again();
            }
        }
    }
    Column {
        id: foot
        anchors {
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        spacing: 6
        bottomPadding: visible ? 10 : 0
        visible: page.there
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        Column {
            x: Theme.pad
            width: parent.width - 2 * x
            visible: page.desk.chosen !== ""
            spacing: 2
            UText {
                objectName: "settingTitle"
                width: parent.width
                text: page.desk.title
                font.weight: Font.DemiBold
            }
            Repeater {
                model: page.desk.about
                UText {
                    required property string modelData
                    objectName: "settingAbout"
                    width: parent?.width ?? 0
                    text: modelData
                    color: Theme.muted
                    font.pixelSize: Theme.small
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
            }
        }
        Flow {
            x: Theme.pad
            width: parent.width - 2 * x
            spacing: 6
            UButton {
                objectName: "settingChange"
                text: page.desk.opens ? qsTr("Change…") : qsTr("Change")
                enabled: page.desk.whyNotChange === ""
                why: page.desk.whyNotChange
                onClicked: page.desk.change()
            }
            UButton {
                objectName: "settingClear"
                text: qsTr("Clear")
                enabled: page.desk.whyNotClear === ""
                why: page.desk.whyNotClear
                onClicked: page.desk.clear()
            }
            UButton {
                objectName: "settingKeep"
                visible: page.desk.canKeep && !page.desk.keeps
                text: qsTr("Keep own value")
                onClicked: page.desk.keep()
            }
            UButton {
                objectName: "settingGiveBack"
                visible: page.desk.canKeep && page.desk.keeps
                text: qsTr("Give back to the fleet")
                onClicked: page.desk.giveBack()
            }
            UText {
                objectName: "settingWhy"
                visible: text !== ""
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                leftPadding: 4
                text: page.desk.chosen === "" ? page.desk.whyNotChange : page.desk.whyNotChange === "" ? page.desk.whyNotClear : ""
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
        Rectangle {
            visible: bar.visible
            width: parent.width
            height: 1
            color: Theme.line
        }
        Row {
            id: bar
            x: Theme.pad
            visible: page.desk.waiting > 0
            spacing: 6
            UText {
                objectName: "settingsWaiting"
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                rightPadding: 8
                text: page.desk.waiting === 1 ? qsTr("1 change") : qsTr("%1 changes").arg(page.desk.waiting)
                font.weight: Font.DemiBold
            }
            UButton {
                objectName: "settingsSave"
                kind: "main"
                text: page.desk.asksFirst ? qsTr("Save…") : qsTr("Save")
                enabled: page.desk.whyNotSave === ""
                why: page.desk.whyNotSave
                onClicked: page.desk.save()
            }
            UButton {
                objectName: "settingsDiscard"
                text: qsTr("Discard")
                enabled: !page.desk.busy
                why: page.desk.whyNotSave
                onClicked: page.desk.discard()
            }
            UText {
                objectName: "settingsWhyNot"
                visible: text !== ""
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                leftPadding: 4
                text: page.desk.whyNotSave
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
    }
    SettingSheet {
        form: page.desk.form
        most: (T.Overlay.overlay?.width ?? 600) - 40
        tall: (T.Overlay.overlay?.height ?? 600) - 190
    }
    JoinSheet {
        form: page.desk.join
    }
}
