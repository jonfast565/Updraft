import QtQuick
import Updraft.Style

// A setting: its name, what it is, where that comes from, and what the machine made of it.
UListRow {
    id: row
    required text
    required property string value
    required property string from
    required property string note
    required property bool own
    required property bool byPerson
    signal opened
    implicitHeight: Theme.slim
    onDoubleClicked: opened()
    Accessible.name: [text, value === "" ? qsTr("not set") : value, from, note, byPerson ? qsTr("approved by a person") : ""].filter(s => s !== "").join(", ")
    contentItem: Item {
        Cell {
            x: Theme.pad
            width: parent.width * 0.4 - x
            text: row.text
        }
        Cell {
            x: parent.width * 0.4 + 8
            width: parent.width * 0.3 - 8
            text: row.value
            font.weight: row.own ? Font.DemiBold : Font.Normal
            color: row.own ? Theme.ink : Theme.muted
        }
        Cell {
            x: parent.width * 0.7 + 8
            width: parent.width * 0.3 - 8 - Theme.pad - (person.visible ? 18 : 0)
            text: row.note !== "" ? row.note : row.from
            font.pixelSize: Theme.small
            color: row.note !== "" ? Theme.tones[4] : Theme.muted
        }
        UIcon {
            id: person
            visible: row.byPerson
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            width: 14
            height: 14
            name: UIcon.Person
            color: Theme.muted
        }
    }
    component Cell: UText {
        anchors.verticalCenter: parent?.verticalCenter
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
        Accessible.ignored: true
    }
}
