pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Where approved policies go. The token is only in its field, until it is saved or this is left.
Column {
    id: page
    required property PublishingForm form
    readonly property bool folder: form.kind === PublishingForm.Folder
    readonly property bool github: form.kind === PublishingForm.GitHub
    readonly property string why: form.whyNot !== "" ? form.whyNot : form.tokenProblem(token.text)
    topPadding: 12
    Connections {
        target: page.form
        function onWiped(): void {
            token.clear();
            reveal.on = false;
        }
    }
    component Entry: FormField {
        id: entry
        required property int slot
        required property string value
        property string sample
        signal typed(string text)
        width: parent?.width ?? 0
        problem: page.form.problems[slot]
        UField {
            objectName: "publish" + entry.slot
            width: parent.width
            text: entry.value
            placeholderText: entry.sample
            wrong: entry.problem !== ""
            Accessible.name: entry.label
            onTextEdited: entry.typed(text)
            onAccepted: page.save()
        }
    }
    function save(): void {
        if (page.why === "") {
            page.form.save(token.text);
        }
    }
    Column {
        x: Theme.pad
        width: Math.min(parent.width - 2 * x, 520)
        spacing: 10
        FormField {
            width: parent.width
            label: qsTr("Approved policies")
            Row {
                width: parent.width
                spacing: 4
                USelect {
                    objectName: "publishTo"
                    width: parent.width - bubble.width - 4
                    model: page.form.kinds
                    currentIndex: page.form.kind
                    Accessible.name: qsTr("Where approved policies are published")
                    onActivated: index => page.form.kind = index
                }
                UInfo {
                    id: bubble
                    about: qsTr("publishing")
                    article: "roll-out-a-version"
                    words: qsTr("After a ring or a recall is approved, the console puts the policy here and checks that it arrived. A folder must be one your web server serves. A fleet server with its own account approves for you, so you need no key. Your own key is never sent.")
                }
            }
        }
        FormField {
            visible: page.folder
            width: parent.width
            label: qsTr("Folder")
            problem: page.form.problems[PublishingForm.FolderField]
            Row {
                width: parent.width
                spacing: 8
                UField {
                    objectName: "publish" + PublishingForm.FolderField
                    width: parent.width - pick.width - 8
                    text: page.form.folder
                    wrong: page.form.problems[PublishingForm.FolderField] !== ""
                    Accessible.name: qsTr("Folder to publish to")
                    onTextEdited: page.form.folder = text
                    onAccepted: page.save()
                }
                UButton {
                    id: pick
                    objectName: "pickFolder"
                    text: qsTr("Choose…")
                    Accessible.name: qsTr("Choose the folder to publish to")
                    onClicked: page.form.chooseFolder()
                }
            }
        }
        Entry {
            visible: page.github
            slot: PublishingForm.RepoField
            label: qsTr("Repository")
            value: page.form.repo
            sample: "acme/policy"
            onTyped: text => page.form.repo = text
        }
        Entry {
            visible: page.github
            slot: PublishingForm.BranchField
            label: qsTr("Branch")
            value: page.form.branch
            onTyped: text => page.form.branch = text
        }
        Entry {
            visible: page.folder || page.github
            slot: PublishingForm.PathField
            label: qsTr("Policy file")
            value: page.form.path
            onTyped: text => page.form.path = text
        }
        Entry {
            visible: page.github
            slot: PublishingForm.ApiField
            label: qsTr("GitHub address")
            value: page.form.api
            onTyped: text => page.form.api = text
        }
        FormField {
            visible: page.github
            width: parent.width
            label: qsTr("GitHub token")
            problem: page.form.tokenProblem(token.text)
            Row {
                width: parent.width
                spacing: 8
                UField {
                    id: token
                    objectName: "publishToken"
                    width: parent.width - (reveal.visible ? reveal.width + 8 : 0)
                    echoMode: reveal.on ? TextInput.Normal : TextInput.Password
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    placeholderText: page.form.tokenHint
                    wrong: page.form.tokenProblem(text) !== ""
                    Accessible.name: qsTr("GitHub token")
                    onAccepted: page.save()
                }
                UButton {
                    id: reveal
                    property bool on: false
                    objectName: "revealToken"
                    text: on ? qsTr("Hide") : qsTr("Show")
                    Accessible.name: on ? qsTr("Hide the token") : qsTr("Show the token")
                    visible: token.text !== ""   // a saved token is never shown
                    onClicked: on = !on
                }
            }
        }
        Row {
            spacing: 8
            UButton {
                objectName: "publishSave"
                kind: "main"
                text: page.form.kind === PublishingForm.ByHand ? qsTr("Save") : qsTr("Save and check")
                enabled: page.why === ""
                why: page.why
                onClicked: page.save()
            }
            UButton {
                objectName: "publishUndo"
                visible: page.form.edited
                kind: "quiet"
                text: qsTr("Undo")
                Accessible.name: qsTr("Undo what was changed here")
                onClicked: page.form.undo()
            }
            UText {
                objectName: "publishUnsaved"
                visible: page.form.edited && page.why === ""
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                text: qsTr("Not saved yet")
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
        UText {
            objectName: "publishWhy"
            width: parent.width
            visible: text !== ""
            text: page.why
            color: Theme.muted
            font.pixelSize: Theme.small
        }
        ToneNote {
            objectName: "publishSaid"
            width: parent.width
            text: page.form.said
            tone: page.form.saidTone
        }
    }
}
