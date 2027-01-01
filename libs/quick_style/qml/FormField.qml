import QtQuick

// A labelled field with its problem under it, as it stands now.
Column {
    id: form
    property string label
    property string problem
    property string hint         // what it stands at, or the form it has to have: no explanation
    property string info         // the explanation, behind a button
    property string article
    default property alias field: slot.data
    spacing: 3
    Row {
        visible: form.label !== ""
        width: parent.width
        spacing: 4
        UText {
            width: Math.min(implicitWidth, parent.width - (more.active ? more.width + 4 : 0))
            text: form.label
            font.weight: Font.Medium
        }
        UInfoSlot {
            id: more
            anchors.verticalCenter: parent.verticalCenter
            about: form.label
            words: form.info
            article: form.article
        }
    }
    Item {
        id: slot
        width: parent.width
        height: childrenRect.height
    }
    UText {
        objectName: "problem"
        width: parent.width
        visible: text !== ""
        text: form.problem !== "" ? form.problem : form.hint
        color: form.problem !== "" ? Theme.tones[5] : Theme.muted
        font.pixelSize: Theme.small
        Accessible.role: form.problem !== "" ? Accessible.AlertMessage : Accessible.StaticText
        Accessible.name: text
    }
}
