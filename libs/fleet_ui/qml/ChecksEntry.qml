pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What must hold after a script: a check each, with its problem under it.
Column {
    id: entry
    required property ChecksModel model
    spacing: 6
    UText {
        text: qsTr("Checks")
        font.weight: Font.Medium
    }
    Repeater {
        model: entry.model.rows
        Column {
            id: check
            required property int index
            required property string key
            required property string name
            required property int kind
            required property string value
            required property string hint
            required property string problem
            width: entry.width
            spacing: 3
            Row {
                width: parent.width
                spacing: 4
                UField {
                    objectName: "checkName" + check.index
                    width: 110
                    text: check.name
                    Accessible.name: qsTr("Name of check %1").arg(check.index + 1)
                    onTextEdited: entry.model.setName(check.key, text)
                }
                USelect {
                    objectName: "checkKind" + check.index
                    width: parent.width - 118 - drop.width
                    model: entry.model.kinds
                    currentIndex: check.kind
                    Accessible.name: qsTr("Kind of check %1").arg(check.index + 1)
                    onActivated: index => entry.model.setKind(check.key, index)
                }
                UIconButton {
                    id: drop
                    objectName: "checkDrop" + check.index
                    glyph: UIcon.Cancel
                    text: qsTr("Remove check %1").arg(check.index + 1)
                    onClicked: entry.model.remove(check.key)
                }
            }
            UField {
                objectName: "checkValue" + check.index
                width: parent.width
                text: check.value
                placeholderText: check.hint
                wrong: check.problem !== ""
                Accessible.name: qsTr("Value of check %1").arg(check.index + 1)
                onTextEdited: entry.model.setValue(check.key, text)
            }
            UText {
                objectName: "checkProblem" + check.index
                width: parent.width
                visible: text !== ""
                text: check.problem
                color: Theme.tones[5]
                font.pixelSize: Theme.small
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
    UButton {
        objectName: "addCheck"
        x: -7
        kind: "quiet"
        text: qsTr("Add check")
        enabled: entry.model.whyNotAdd === ""
        why: entry.model.whyNotAdd
        onClicked: entry.model.add()
    }
}
