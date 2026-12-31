pragma ComponentBehavior: Bound
import QtQuick

// Names to tick, and a field for one that nothing has reported yet.
FormField {
    id: pick
    required property PickModel model
    property bool adds: true
    property string placeholder: qsTr("Another name")
    property int tall: 118
    readonly property string typedProblem: adds ? model.problem(typed.text) : ""
    problem: typedProblem
    Column {
        width: parent.width
        spacing: 4
        Rectangle {
            visible: list.count > 0
            width: parent.width
            height: Math.min(pick.tall, list.contentHeight + 2)
            color: Theme.page
            border.width: list.activeFocus ? 2 : 1
            border.color: list.activeFocus ? Theme.accent : Theme.line
            TickList {
                id: list
                anchors {
                    fill: parent
                    margins: 1
                }
                name: pick.label
                model: pick.model.rows
                onToggled: key => pick.model.toggle(key)
            }
        }
        Row {
            visible: pick.adds
            width: parent.width
            spacing: 8
            UField {
                id: typed
                objectName: "add"
                width: parent.width - add.width - 8
                placeholderText: pick.placeholder
                wrong: pick.typedProblem !== ""
                Accessible.name: qsTr("%1: %2").arg(pick.label).arg(pick.placeholder)
                onAccepted: add.clicked()
            }
            UButton {
                id: add
                text: qsTr("Add")
                Accessible.name: qsTr("Add to %1").arg(pick.label)
                enabled: typed.text.trim() !== "" && pick.typedProblem === ""
                onClicked: {
                    if (pick.model.add(typed.text)) {
                        typed.text = "";
                    }
                }
            }
        }
    }
}
