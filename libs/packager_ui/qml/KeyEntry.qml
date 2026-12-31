import QtQuick
import Updraft.Style

// Which key signs. Not there while the saved one does.
FormField {
    id: entry
    required property KeyModel model
    property bool wanted: true   // there is something to sign
    visible: wanted && model.asks
    label: qsTr("Approval key")
    problem: model.problem !== "" ? model.problem : model.note
    Column {
        width: parent.width
        spacing: 4
        Row {
            width: parent.width
            spacing: 8
            UText {
                objectName: "keyName"
                width: parent.width - buttons.width - 8
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideMiddle
                wrapMode: Text.NoWrap
                text: entry.model.saved ? qsTr("Saved on this computer") : entry.model.file !== "" ? entry.model.file : entry.model.other === "" ? qsTr("None saved on this computer") : qsTr("None chosen")
                color: entry.model.ready ? Theme.ink : Theme.muted
            }
            Row {
                id: buttons
                spacing: 8
                UButton {
                    objectName: "keyFile"
                    visible: !entry.model.saved
                    text: qsTr("Choose file…")
                    Accessible.name: qsTr("Choose the approval key file")
                    onClicked: entry.model.choose()
                }
                UButton {
                    objectName: "otherKey"
                    visible: text !== ""
                    kind: "quiet"
                    text: entry.model.other
                    onClicked: entry.model.switchOver()
                }
            }
        }
        Row {
            visible: entry.model.mayRemember && entry.model.ready
            spacing: 6
            UTick {
                id: keep
                objectName: "rememberKey"
                text: qsTr("Remember on this computer")
                on: entry.model.remember
                focusPolicy: Qt.StrongFocus
                onClicked: entry.model.remember = !entry.model.remember
            }
            UText {
                text: keep.text
                Accessible.ignored: true
                TapHandler {
                    onTapped: keep.clicked()
                }
            }
        }
    }
}
