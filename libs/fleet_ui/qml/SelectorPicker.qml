pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// Groups, categories, tags and machines to tick, found by typing.
Column {
    id: picker
    required property SelectorModel model
    property string name
    property int tall: 150
    spacing: 4
    UField {
        objectName: "selectorSearch"
        width: parent.width
        placeholderText: qsTr("Group, category, tag or machine")
        text: picker.model.search
        Accessible.name: qsTr("%1: search").arg(picker.name)
        onTextEdited: picker.model.search = text
    }
    Rectangle {
        width: parent.width
        height: picker.tall
        color: Theme.page
        border.width: list.activeFocus ? 2 : 1
        border.color: list.activeFocus ? Theme.accent : Theme.line
        TickList {
            id: list
            anchors {
                fill: parent
                margins: 1
            }
            name: picker.name
            model: picker.model.rows
            onToggled: key => picker.model.toggle(key)
            section.property: "group"
            section.delegate: GroupHeading {
                required property string section
                text: section
            }
        }
        UText {
            anchors.centerIn: parent
            visible: list.count === 0
            text: picker.model.total === 0 ? qsTr("No machines yet") : qsTr("No match")
            color: Theme.muted
        }
    }
    UText {
        width: parent.width
        visible: text !== ""
        text: picker.model.text
        color: Theme.muted
        font.pixelSize: Theme.small
    }
}
