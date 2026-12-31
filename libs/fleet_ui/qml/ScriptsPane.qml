pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One run on one machine: its script, what it printed and its checks. Several are only stopped or paused together.
Item {
    id: pane
    required property ScriptsDesk desk
    readonly property bool shown: desk.state === ScriptsDesk.Shown && desk.chosen > 0
    readonly property bool one: shown && desk.chosen === 1
    Column {
        id: head
        visible: pane.shown
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        UText {
            objectName: "scriptTitle"
            width: parent.width
            text: pane.desk.name
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Row {
            visible: pane.one
            width: parent.width
            spacing: 12
            UBadge {
                id: badge
                objectName: "scriptStatus"
                text: pane.desk.status
                tone: pane.desk.tone
            }
            UText {
                objectName: "scriptAbout"
                width: parent.width - badge.width - 12
                text: pane.desk.about
                color: Theme.muted
            }
        }
        Flow {
            width: parent.width
            spacing: 8
            UButton {
                objectName: "scriptResults"
                visible: pane.one
                kind: "main"
                text: qsTr("Results")
                Accessible.name: qsTr("Results on all its machines")
                onClicked: pane.desk.showResults()
            }
            UButton {
                objectName: "editScript"
                visible: pane.one
                text: qsTr("Open in editor")
                enabled: pane.desk.hasScript && pane.desk.whyNot === ""
                why: pane.desk.whyNot !== "" ? pane.desk.whyNot : qsTr("There is no script to open.")
                onClicked: pane.desk.edit()
            }
            Repeater {
                model: pane.desk.acts
                UButton {
                    required property var modelData
                    objectName: "scriptAct" + modelData.op
                    text: modelData.text
                    enabled: modelData.on
                    why: modelData.why
                    onClicked: pane.desk.act(modelData.op)
                }
            }
        }
        UText {
            objectName: "actsNote"
            width: parent.width
            visible: text !== ""
            text: pane.desk.whyNot !== "" ? pane.desk.whyNot : pane.desk.actsNote
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        UChoice {
            objectName: "scriptTabs"
            beyond: Theme.pad
            visible: pane.one
            x: -8
            name: qsTr("Show")
            options: [qsTr("Script"), qsTr("Output"), qsTr("Checks")]
            current: pane.desk.tab
            onPicked: index => pane.desk.tab = index
        }
    }
    Item {
        id: page
        visible: pane.one
        anchors {
            left: parent.left
            right: parent.right
            top: head.bottom
            bottom: parent.bottom
            leftMargin: Theme.pad
            rightMargin: Theme.pad
            topMargin: 8
            bottomMargin: 8
        }
        Item {
            anchors.fill: parent
            visible: pane.desk.tab === ScriptsDesk.Script
            Column {
                id: about
                width: parent.width
                spacing: 4
                bottomPadding: 6
                ToneNote {
                    objectName: "scriptSource"
                    width: parent.width
                    text: pane.desk.source
                    tone: pane.desk.sourceTone
                }
                ToneNote {
                    objectName: "scriptSeal"
                    width: parent.width
                    text: pane.desk.sealNote
                    tone: pane.desk.sealTone
                }
                UButton {
                    objectName: "openScriptKey"
                    visible: pane.desk.locked
                    text: qsTr("Open with key…")
                    onClicked: pane.desk.feed.openKey()
                }
                UText {
                    objectName: "scriptSettings"
                    visible: text !== ""
                    width: parent.width
                    text: pane.desk.settings
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
            }
            ScriptText {
                anchors {
                    left: parent.left
                    right: parent.right
                    top: about.bottom
                    bottom: sumLine.visible ? sumLine.top : parent.bottom
                    bottomMargin: sumLine.visible ? 4 : 0
                }
                text: pane.desk.script
                language: pane.desk.language
                blank: pane.desk.noScript
            }
            Item {
                id: sumLine
                visible: pane.desk.fingerprint !== ""
                anchors.bottom: parent.bottom
                width: parent.width
                height: sum.height
                UText {
                    id: algorithm
                    text: qsTr("SHA-256")
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
                USelectable {
                    id: sum
                    objectName: "scriptFingerprint"
                    x: algorithm.width + 8
                    width: parent.width - x
                    text: pane.desk.fingerprint
                    font.family: Theme.mono
                    font.pixelSize: Theme.small
                    color: Theme.muted
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: qsTr("Fingerprint of the script text: %1").arg(text)
                }
            }
        }
        OutputText {
            anchors.fill: parent
            visible: pane.desk.tab === ScriptsDesk.Output
            feed: pane.desk.feed
        }
        ListView {
            id: checks
            objectName: "scriptChecks"
            x: -Theme.pad
            width: parent.width + 2 * Theme.pad
            height: parent.height
            visible: pane.desk.tab === ScriptsDesk.Checks
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: pane.desk.checks
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Checks")
            delegate: UListRow {
                id: check
                required property string name
                required property string what
                required property string result
                required tone
                width: checks.width
                hoverEnabled: false
                text: name
                line: what
                Accessible.name: [name, what, result].filter(s => s !== "").join(", ")
                tail: UBadge {
                    text: check.result
                    tone: check.tone
                }
            }
        }
        UText {
            visible: checks.visible && checks.count === 0
            text: qsTr("No checks.")
            color: Theme.muted
        }
    }
    UEmpty {
        objectName: "noScripts"
        anchors.fill: parent
        visible: !pane.shown
        glyph: pane.desk.state === ScriptsDesk.Failed ? UIcon.Alert : pane.desk.state === ScriptsDesk.NoMatch ? UIcon.Search : UIcon.Details
        title: pane.desk.state === ScriptsDesk.Shown ? qsTr("Choose a script") : pane.desk.title
        text: pane.desk.words
        action: pane.desk.state === ScriptsDesk.Failed ? qsTr("Try again") : pane.desk.state === ScriptsDesk.NoMatch ? qsTr("Clear filters") : pane.desk.state === ScriptsDesk.Empty && pane.desk.whyNot === "" ? qsTr("New script") : ""
        onTriggered: pane.desk.state === ScriptsDesk.Failed ? pane.desk.retry() : pane.desk.state === ScriptsDesk.NoMatch ? pane.desk.clearFilters() : pane.desk.newScript()
    }
}
