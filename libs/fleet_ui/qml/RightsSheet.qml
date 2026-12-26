import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// What an account may approve, and whether a request is really from who it says.
USheet {
    id: sheet
    required property RightsForm form
    readonly property bool whole: form.takes === ""     // its own kind, name and rights
    readonly property real tall: T.Overlay.overlay?.height ?? 600
    readonly property real lists: Math.max(48, Math.min(170, tall - 440))   // of machines: the buttons stay on a small screen
    objectName: "rightsSheet"
    title: form.title
    width: Math.min(form.automation ? 720 : 520, (T.Overlay.overlay?.width ?? 560) - 40)
    stays: true
    verb: form.verb
    ready: form.whyNot === ""
    why: form.whyNot
    first: form.granting ? same : null
    onSubmitted: form.submit()
    onClosed: form.close()
    Connections {
        target: sheet.form
        function onAsked(): void { sheet.open(); }
        function onFinished(): void { sheet.close(); }
    }
    FormField {
        visible: sheet.form.granting
        width: parent.width
        label: qsTr("Fingerprint")
        Item {
            width: parent.width
            height: digits.height
            USelectable { id: digits; objectName: "grantFingerprint"; width: parent.width - 36; text: sheet.form.fingerprint; font.family: Theme.mono; font.pixelSize: Theme.small; wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere; Accessible.name: qsTr("Fingerprint: %1").arg(text) }
            UInfo { anchors { right: parent.right; verticalCenter: digits.verticalCenter } about: qsTr("the fingerprint"); words: qsTr("Ask outside this server, for example by phone. Otherwise the server could substitute its own key.") }
        }
    }
    UCheck { id: same; objectName: "compared"; visible: sheet.form.granting; width: parent.width; text: qsTr("I compared this fingerprint with whoever asked"); on: sheet.form.compared; onClicked: sheet.form.compared = !sheet.form.compared }
    FormField { visible: sheet.form.granting; width: parent.width; label: qsTr("For"); hint: sheet.form.takes; USelect { objectName: "grantFor"; width: parent.width; model: sheet.form.places; currentIndex: sheet.form.place; Accessible.name: qsTr("What the certificate is for"); onActivated: index => sheet.form.place = index } }
    Row {
        visible: sheet.form.granting && sheet.whole
        width: parent.width
        spacing: 8
        FormField { width: (parent.width - 8) * 0.35; label: qsTr("Kind"); USelect { objectName: "grantKind"; width: parent.width; model: sheet.form.kinds; currentIndex: sheet.form.kind; Accessible.name: qsTr("Kind of account"); onActivated: index => sheet.form.kind = index } }
        FormField { width: (parent.width - 8) * 0.65; label: qsTr("Shown name"); problem: sheet.form.labelProblem; UField { objectName: "grantLabel"; width: parent.width; text: sheet.form.label; placeholderText: sheet.form.account; wrong: sheet.form.labelProblem !== ""; Accessible.name: qsTr("Shown name"); onTextEdited: sheet.form.label = text } }
    }
    Row {
        visible: sheet.whole
        width: parent.width
        spacing: 12
        FormField {
            width: sheet.form.automation ? (parent.width - 12) * 0.36 : parent.width
            problem: sheet.form.rightsProblem
            Item {
                width: parent.width
                height: may.height + rights.height + 2
                UText { id: may; anchors.verticalCenter: tell.verticalCenter; text: qsTr("May"); font.weight: Font.Medium }
                UInfo { id: tell; anchors.left: may.right; about: qsTr("rights"); words: qsTr("release and grant let new software in. policy decides who gets which version. The others are commands to machines. A fleet server can hold policy, settings and software only. Automation approves commands on the fleet server without a person: only these, once and at once, for 30 days, and only where automation.enabled is on.") }
                TickList { id: rights; objectName: "rights"; anchors.top: tell.bottom; width: parent.width; height: Math.min(contentHeight, sheet.form.automation ? sheet.lists + 64 : Math.max(84, sheet.tall - 390)); name: qsTr("What it may do"); model: sheet.form.rights; onToggled: key => sheet.form.toggle(key) }
            }
        }
        FormField { visible: sheet.form.automation; width: (parent.width - 12) * 0.64; label: qsTr("On"); TargetPicker { width: parent.width; model: sheet.form.machines; named: true; tall: sheet.lists } }
    }
    ToneNote { objectName: "automationDoubt"; visible: text !== ""; width: parent.width; text: sheet.form.doubt; tone: 4 }
}
