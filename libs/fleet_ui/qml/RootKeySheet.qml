pragma ComponentBehavior: Bound
import QtQuick
import QtQml.Models
import Updraft.Style
import Updraft.Fleet.People

// The main key for one change to who may approve.
USheet {
    id: sheet
    required property RootKeyForm form
    objectName: "rootSheet"
    title: form.title
    width: 480
    stays: true
    danger: form.lossy
    verb: form.verb
    ready: form.whyNot === ""
    why: form.whyNot
    first: form.asksPrint ? readOut : form.saved ? null : pick
    onSubmitted: form.approve()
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
    UText {
        objectName: "rootSummary"
        width: parent.width
        text: sheet.form.summary
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
    }
    Item {
        visible: sheet.form.warning !== ""
        width: parent.width
        height: told.height
        UIcon {
            width: 16
            height: 16
            y: 1
            name: UIcon.Alert
            color: Theme.tones[sheet.form.lossy ? 5 : 4]
        }
        UText {
            id: told
            objectName: "rootWarning"
            x: 24
            width: parent.width - x
            text: sheet.form.warning
        }
    }
    FormField {
        visible: sheet.form.lasting
        width: parent.width
        label: qsTr("Lasts")
        Item {
            width: parent.width
            height: Math.max(lasts.height, tellLasts.height)
            UChoice {
                id: lasts
                objectName: "rootLasts"
                x: -8
                name: qsTr("How long the certificate lasts")
                options: [qsTr("90 days"), qsTr("30 days")]
                current: sheet.form.shorter ? 1 : 0
                onPicked: index => sheet.form.shorter = index === 1
            }
            UInfo {
                id: tellLasts
                anchors.right: parent.right
                about: qsTr("how long it lasts")
                article: "approval-key"
                words: qsTr("This key can run code. A machine that never hears that it was revoked trusts it until the certificate ends. With 30 days that is sooner, and it is renewed more often.")
            }
        }
    }
    FormField {
        visible: sheet.form.asksPrint
        width: parent.width
        label: qsTr("Fingerprint, as its owner reads it out")
        problem: sheet.form.printProblem
        Item {
            width: parent.width
            height: readOut.height
            UField {
                id: readOut
                objectName: "readOut"
                width: parent.width - 36
                text: sheet.form.print
                placeholderText: qsTr("At least the first 8 characters")
                font.family: Theme.mono
                wrong: sheet.form.printProblem !== ""
                Accessible.name: qsTr("Fingerprint, as its owner reads it out")
                onTextEdited: sheet.form.print = text
            }
            UInfo {
                anchors {
                    right: parent.right
                    verticalCenter: readOut.verticalCenter
                }
                about: qsTr("the fingerprint")
                article: "approval-key"
                words: qsTr("Ask whoever made the key, outside this server, for example by phone. The server passed the request on and could have put its own key there. A fleet server prints its fingerprint when it starts, and updraftctl key show prints a person's.")
            }
        }
    }
    FormField {
        visible: sheet.form.wholePrint !== ""
        width: parent.width
        label: qsTr("It fits. The whole fingerprint, to compare the rest")
        USelectable {
            objectName: "wholePrint"
            width: parent.width
            text: sheet.form.wholePrint
            font.family: Theme.mono
            font.pixelSize: Theme.small
            wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
            Accessible.name: qsTr("Fingerprint: %1").arg(text)
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Main key")
        problem: sheet.form.problem
        Item {
            width: parent.width
            height: Theme.control
            UText {
                objectName: "rootFile"
                width: parent.width - pick.width - tell.width - 12
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideMiddle
                wrapMode: Text.NoWrap
                text: sheet.form.saved ? qsTr("Saved on this computer") : sheet.form.file !== "" ? sheet.form.file : qsTr("None chosen")
                color: sheet.form.saved || sheet.form.file !== "" ? Theme.ink : Theme.muted
            }
            UButton {
                id: pick
                objectName: sheet.form.saved ? "forgetRoot" : "chooseRoot"
                anchors {
                    right: tell.left
                    rightMargin: 4
                }
                text: sheet.form.saved ? qsTr("Forget") : qsTr("Choose…")
                menu: !sheet.form.saved && sheet.form.recent.length > 0
                Accessible.name: sheet.form.saved ? qsTr("Forget the saved main key") : qsTr("Choose the main key file")
                onClicked: sheet.form.saved ? sheet.form.forget() : menu ? files.popup(pick, 0, pick.height + 2) : sheet.form.choose()
            }
            UInfo {
                id: tell
                anchors.right: parent.right
                about: qsTr("the main key")
                article: "lost-or-stolen-key"
                words: qsTr("It controls who may do what, so keep it on a drive that is not always connected. It is not sent anywhere.")
            }
            UMenu {
                id: files
                Instantiator {
                    model: sheet.form.recent
                    delegate: UMenuItem {
                        required property string modelData
                        text: modelData
                        onTriggered: sheet.form.use(modelData)
                    }
                    onObjectAdded: (at, item) => files.insertItem(at, item as UMenuItem)
                    onObjectRemoved: (at, item) => files.removeItem(item as UMenuItem)
                }
                UMenuItem {
                    text: qsTr("Browse…")
                    onTriggered: sheet.form.choose()
                }
            }
        }
    }
    Item {
        visible: sheet.form.mayKeep
        width: parent.width
        height: keep.height
        UCheck {
            id: keep
            objectName: "keepRoot"
            width: parent.width - 32
            text: qsTr("Keep it on this computer for 30 days")
            on: sheet.form.keep
            onClicked: sheet.form.keep = !sheet.form.keep
        }
        UInfo {
            anchors {
                right: parent.right
                verticalCenter: keep.verticalCenter
            }
            about: qsTr("keeping the main key")
            article: "lost-or-stolen-key"
            words: qsTr("Certificates then renew automatically while this console is open. But anyone who gets into this computer's key store controls the whole fleet.")
        }
    }
}
