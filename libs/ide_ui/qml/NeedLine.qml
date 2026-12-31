pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One thing a computer needs: what, and the least that will do.
Item {
    id: line
    required property NeedRow entry
    property bool ticks: false          // it can be switched on and off
    property bool removes: false
    readonly property Item first: entry.named ? called : least
    width: parent?.width ?? 0
    height: Math.max(Theme.control + 4, said.visible ? said.y + said.height + 4 : 0)
    UCheck {
        id: tick
        objectName: "on-" + line.entry.id
        visible: line.ticks
        x: -2
        y: (Theme.control + 4 - height) / 2
        width: 160
        text: line.entry.title
        on: line.entry.on
        onClicked: line.entry.on = !line.entry.on
    }
    UText {
        id: words
        visible: !line.ticks && !line.entry.named
        y: 8
        width: line.entry.measured ? 160 : parent.width - 40
        text: line.entry.title
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
    }
    UField {
        id: called
        objectName: "name-" + line.entry.index
        visible: line.entry.named
        y: 2
        width: 150
        text: line.entry.name
        wrong: line.entry.nameProblem !== ""
        Accessible.name: qsTr("Command of the program")
        Accessible.description: line.entry.nameProblem
        onTextEdited: line.entry.name = text
        onEditingFinished: line.entry.leave()
        Keys.onEscapePressed: line.entry.revert()
    }
    UText {
        visible: line.entry.measured
        x: 168
        y: 8
        text: qsTr("at least")
        color: Theme.muted
        Accessible.ignored: true
    }
    UField {
        id: least
        objectName: "least-" + (line.removes ? line.entry.index : line.entry.id)
        visible: line.entry.measured
        x: 222
        y: 2
        width: Math.min(150, parent.width - x - (line.removes ? 36 : 0))
        enabled: !line.ticks || line.entry.on
        opacity: enabled ? 1 : 0.5
        text: line.entry.least
        placeholderText: line.entry.example
        wrong: line.entry.leastProblem !== ""
        Accessible.name: line.ticks || line.removes ? qsTr("Oldest version of %1").arg(line.entry.named ? line.entry.name : line.entry.title) : line.entry.title
        Accessible.description: line.entry.leastProblem
        onTextEdited: line.entry.least = text
        onEditingFinished: line.entry.leave()
        Keys.onEscapePressed: line.entry.revert()
    }
    UText {
        visible: !line.entry.editable
        anchors {
            right: parent.right
        }
        y: 8
        text: qsTr("Edit in the script")
        font.pixelSize: Theme.small
        color: Theme.muted
    }
    UIconButton {
        objectName: "remove-" + line.entry.index
        visible: line.removes && line.entry.editable
        x: least.x + least.width + 6
        y: 2
        glyph: UIcon.Cancel
        text: qsTr("Remove %1").arg(line.entry.named ? line.entry.name : line.entry.title)
        onClicked: line.entry.remove()
    }
    UText {
        id: said
        objectName: "problem-" + (line.removes ? line.entry.index : line.entry.id)
        visible: text !== ""
        y: Theme.control + 5
        width: parent.width
        text: line.entry.nameProblem !== "" ? line.entry.nameProblem : line.entry.leastProblem
        color: Theme.tones[5]
        font.pixelSize: Theme.small
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
