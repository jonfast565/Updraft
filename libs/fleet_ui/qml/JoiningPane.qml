pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.People

// One machine that joined, or one code: what is known of it, and what a person may do.
Item {
    id: pane
    required property JoiningDesk desk
    Flickable {
        id: flick
        visible: pane.desk.name !== "" && pane.desk.state === JoiningDesk.Shown
        anchors.fill: parent
        contentHeight: all.height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: flick.width
            topPadding: 10
            spacing: 8
            UText {
                objectName: "joiningName"
                x: Theme.pad
                width: parent.width - 2 * x
                text: pane.desk.name
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Row {
                x: Theme.pad
                spacing: 4
                visible: pane.desk.isMachine
                UBadge {
                    objectName: "standing"
                    anchors.verticalCenter: parent.verticalCenter
                    text: pane.desk.standing
                    tone: pane.desk.tone
                }
                UInfo {
                    objectName: "aboutVouching"
                    about: qsTr("vouching")
                    article: "add-a-machine"
                    words: qsTr("Every machine has a key of its own and proves with it what it reports. Vouch only if you know whose key it is: the machine joined with your code, or you compared its fingerprint (updraftd fingerprint). After that no server can swap the key or the machine's name.")
                }
            }
            UText {
                visible: !pane.desk.isMachine
                x: Theme.pad
                text: qsTr("Code")
                color: Theme.muted
            }
            Repeater {
                model: pane.desk.warnings
                ToneNote {
                    required property var modelData
                    objectName: "joiningWarning"
                    x: Theme.pad
                    width: all.width - 2 * x
                    text: modelData.text
                    tone: modelData.tone
                }
            }
            Flow {
                x: Theme.pad
                width: parent.width - 2 * x
                spacing: 8
                visible: pane.desk.isMachine
                UButton {
                    objectName: "vouch"
                    visible: pane.desk.canVouch
                    kind: "main"
                    text: pane.desk.vouchAsks ? qsTr("Vouch…") : qsTr("Vouch")
                    Accessible.name: qsTr("Vouch for %1").arg(pane.desk.name)
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.vouch()
                }
                UButton {
                    objectName: "shut"
                    text: pane.desk.shutOut ? qsTr("Let in") : qsTr("Shut out…")
                    enabled: pane.desk.whyNotShut === ""
                    why: pane.desk.whyNotShut
                    onClicked: pane.desk.shut()
                }
                UButton {
                    objectName: "again"
                    text: qsTr("Let join again…")
                    enabled: pane.desk.whyNotAgain === ""
                    why: pane.desk.whyNotAgain
                    onClicked: pane.desk.again()
                }
            }
            UButton {
                objectName: "removeCode"
                visible: !pane.desk.isMachine
                x: Theme.pad
                text: qsTr("Remove…")
                Accessible.name: qsTr("Remove the code %1").arg(pane.desk.name)
                enabled: pane.desk.whyNot === ""
                why: pane.desk.whyNot
                onClicked: pane.desk.removeCode()
            }
            UText {
                objectName: "joiningWhyNot"
                x: Theme.pad
                width: parent.width - 2 * x
                visible: pane.desk.isMachine && text !== ""
                text: pane.desk.whyNotShut !== "" ? pane.desk.whyNotShut : pane.desk.whyNotAgain
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Column {
                width: parent.width
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Repeater {
                    model: pane.desk.facts
                    UFact {
                        required property var modelData
                        name: modelData.name
                        value: modelData.value
                    }
                }
                // Not to be copied from here: whoever compares it takes it from the machine.
                Item {
                    visible: pane.desk.isMachine
                    width: parent.width
                    height: shownPrint.height + 9
                    UText {
                        x: Theme.pad
                        y: 4
                        width: parent.width * 0.42 - x
                        text: qsTr("Key the server has")
                        color: Theme.muted
                    }
                    UText {
                        id: shownPrint
                        objectName: "fingerprint"
                        x: parent.width * 0.42 + 8
                        y: 4
                        width: parent.width - x - Theme.pad
                        text: pane.desk.fingerprint
                        font.family: Theme.mono
                        wrapMode: Text.WrapAnywhere
                        Accessible.role: Accessible.StaticText
                        Accessible.name: qsTr("Fingerprint of the key the server has: %1").arg(text)
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                }
            }
        }
    }
    UEmpty {
        objectName: "noJoining"
        anchors.fill: parent
        visible: !flick.visible
        glyph: pane.desk.state === JoiningDesk.Failed ? UIcon.Alert : pane.desk.state === JoiningDesk.NoMatch ? UIcon.Search : UIcon.Computer
        title: pane.desk.title
        text: pane.desk.words
        action: pane.desk.state === JoiningDesk.Failed ? qsTr("Try again") : pane.desk.state === JoiningDesk.Empty ? qsTr("New code…") : pane.desk.state === JoiningDesk.NoMatch ? qsTr("Clear the search") : ""
        onTriggered: pane.desk.state === JoiningDesk.Failed ? pane.desk.retry() : pane.desk.state === JoiningDesk.Empty ? pane.desk.newCode() : pane.desk.search = ""
    }
}
