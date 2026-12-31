import QtQuick

// A labelled field with its problem under it, as it stands now.
Column {
    id: form
    property string label
    property string problem
    property string hint
    default property alias field: slot.data
    spacing: 3
    UText {
        visible: text !== ""
        text: form.label
        font.weight: Font.Medium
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
