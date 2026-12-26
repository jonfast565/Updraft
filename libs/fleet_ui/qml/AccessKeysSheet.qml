pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Keys for AI clients and other programs, and the programs that signed somebody in: the list, a new key, and the new one as it is shown once.
USheet {
    id: sheet
    required property AccessKeysDesk desk
    readonly property int step: desk.step
    readonly property bool listed: step === AccessKeysDesk.List
    readonly property bool making: step === AccessKeysDesk.New
    readonly property bool made: step === AccessKeysDesk.Made
    readonly property string whyNot: making ? desk.whyNotCreate(password.text) : made && !desk.kept ? qsTr("Keep the key first.") : ""
    objectName: "accessKeysSheet"
    title: making ? qsTr("New access key") : made ? qsTr("Your access key") : qsTr("Access keys")
    words: made ? qsTr("It is shown only now. Whoever has it can do what you ticked, in your name.") : listed ? qsTr("They let AI clients use this server in the name of whoever made them or signed in.") : ""
    width: Math.min(560, (T.Overlay.overlay?.width ?? 600) - 40)
    stays: true
    bare: !making
    backs: making
    verb: qsTr("Make key")
    ready: whyNot === ""
    why: whyNot
    closePolicy: made || desk.busy ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape
    function begin(): void { if (visible) (listed ? add : making ? named : copy).forceActiveFocus(Qt.TabFocusReason); }
    onSubmitted: desk.create(password.text)
    onBack: desk.back()
    onClosed: { password.text = ""; desk.close(); }
    Connections {
        target: sheet.desk
        function onAsked(): void { sheet.open(); }
        function onFinished(): void { sheet.close(); }
        function onStepChanged(): void { password.text = ""; Qt.callLater(sheet.begin); }
    }
    ToneNote { objectName: "keysNote"; visible: sheet.listed && text !== ""; width: parent.width; text: sheet.desk.note; tone: 4 }
    Flickable {
        visible: sheet.listed && sheet.desk.rows.count > 0
        width: parent.width
        height: Math.min(contentHeight, 300)
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: parent.width - 8
            Repeater {
                model: sheet.desk.rows
                Item {
                    id: row
                    required property string key
                    required property string text
                    required property string line
                    required property int tone
                    required property bool connected
                    objectName: "accessKey-" + key
                    width: all.width
                    height: said.height + 9
                    Accessible.role: Accessible.ListItem
                    Accessible.name: text + ", " + line
                    Column {
                        id: said
                        y: 4
                        width: parent.width - over.width - 8
                        UText { width: parent.width; text: row.text; font.weight: Font.Medium; Accessible.ignored: true }
                        UText { width: parent.width; text: row.line; color: row.tone <= 1 ? Theme.muted : Theme.tones[row.tone]; font.pixelSize: Theme.small; Accessible.ignored: true }
                    }
                    UButton { id: over; objectName: "endKey-" + row.key; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: row.connected ? qsTr("Disconnect…") : qsTr("End…"); Accessible.name: (row.connected ? qsTr("Disconnect %1") : qsTr("End the access key %1")).arg(row.text); onClicked: sheet.desk.end(row.key) }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
                }
            }
        }
    }
    UText { objectName: "keysState"; visible: sheet.listed && text !== ""; width: parent.width; color: Theme.muted; text: sheet.desk.state === AccessKeysDesk.Loading ? qsTr("Loading") : sheet.desk.state === AccessKeysDesk.Empty ? qsTr("There are none yet.") : "" }
    ToneNote { objectName: "keysProblem"; visible: sheet.listed && text !== ""; width: parent.width; text: sheet.desk.problem; tone: 5 }
    UButton { objectName: "keysAgain"; visible: sheet.listed && sheet.desk.state === AccessKeysDesk.Failed; kind: "quiet"; text: qsTr("Try again"); Accessible.name: qsTr("Load the access keys again"); onClicked: sheet.desk.load() }

    FormField { visible: sheet.listed && sheet.desk.signInAt !== ""; width: parent.width; label: qsTr("Sign in without a key"); USelectable { objectName: "signInAt"; width: parent.width; text: sheet.desk.signInAt; font.family: Theme.mono; Accessible.name: qsTr("Address to sign in at") } }
    UButton { objectName: "copySignIn"; visible: sheet.listed && sheet.desk.signInAt !== ""; text: qsTr("Copy command for Claude Code"); onClicked: sheet.desk.copySignIn() }

    FormField { visible: sheet.making; width: parent.width; label: qsTr("Name"); problem: sheet.desk.nameProblem; hint: qsTr("Where it is used, such as: Claude on my laptop"); UField { id: named; objectName: "keyName"; width: parent.width; text: sheet.desk.name; wrong: sheet.desk.nameProblem !== ""; Accessible.name: qsTr("Name"); onTextEdited: sheet.desk.name = text; onAccepted: password.forceActiveFocus(Qt.TabFocusReason) } }
    FormField { visible: sheet.making; width: parent.width; label: qsTr("Works for"); USelect { objectName: "keyPeriod"; width: Math.min(200, parent.width); model: sheet.desk.periods; currentIndex: sheet.desk.period; Accessible.name: qsTr("Works for"); onActivated: index => sheet.desk.period = index } }
    Column {
        visible: sheet.making
        x: -2
        width: parent.width
        Repeater {
            model: sheet.desk.scopes
            UCheck {
                required text
                required hint
                required property string key
                required property bool ticked
                required property string whyNot
                objectName: "scope-" + key
                width: parent.width
                on: ticked
                enabled: whyNot === "" && key !== "read"
                onClicked: sheet.desk.toggle(key)
            }
        }
    }
    FormField { visible: sheet.making; width: parent.width; label: qsTr("Your password"); UField { id: password; objectName: "keyPassword"; width: parent.width; echoMode: TextInput.Password; Accessible.name: qsTr("Your password"); onAccepted: if (sheet.ready) sheet.submitted() } }
    UText { objectName: "keyRefused"; visible: sheet.making && text !== ""; width: parent.width; text: sheet.desk.refused; color: Theme.tones[5]; Accessible.role: Accessible.AlertMessage; Accessible.name: text }

    FormField { visible: sheet.made; width: parent.width; label: qsTr("Key"); USelectable { objectName: "keySecret"; width: parent.width; text: sheet.desk.secret; font.family: Theme.mono; Accessible.name: qsTr("Key") } }
    FormField { visible: sheet.made; width: parent.width; label: qsTr("Address"); USelectable { objectName: "keyAddress"; width: parent.width; text: sheet.desk.address; font.family: Theme.mono; Accessible.name: qsTr("Address") } }
    Row {
        visible: sheet.made
        spacing: 4
        UButton { id: copy; objectName: "copyAccessKey"; text: qsTr("Copy key"); onClicked: sheet.desk.copyKey() }
        UButton { objectName: "copyCommand"; text: qsTr("Copy command for Claude Code"); onClicked: sheet.desk.copyCommand() }
    }
    UCheck { objectName: "keptKey"; visible: sheet.made; width: parent.width; text: qsTr("I have kept the key somewhere safe"); on: sheet.desk.kept; onClicked: sheet.desk.kept = !sheet.desk.kept }

    Item {
        visible: sheet.bare
        width: parent.width
        height: Theme.control
        UButton { id: add; objectName: "newAccessKey"; visible: sheet.listed; kind: "main"; text: qsTr("New key…"); enabled: why === ""; why: sheet.desk.whyNotMake; onClicked: sheet.desk.start() }
        UText { objectName: "whyNotKey"; visible: text !== ""; anchors { left: sheet.listed ? add.right : parent.left; leftMargin: sheet.listed ? 10 : 0; right: leave.left; rightMargin: 10; verticalCenter: parent.verticalCenter } text: sheet.listed ? sheet.desk.whyNotMake : sheet.whyNot; color: Theme.muted; font.pixelSize: Theme.small }
        UButton { id: leave; objectName: "leaveKeys"; anchors.right: parent.right; text: sheet.made ? qsTr("Done") : qsTr("Close"); kind: sheet.made ? "main" : "plain"; enabled: sheet.ready; why: sheet.whyNot; onClicked: sheet.made ? sheet.desk.back() : sheet.close() }
    }
}
