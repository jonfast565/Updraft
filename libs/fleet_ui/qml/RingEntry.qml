pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// One ring of a staged rollout: who, how long it is watched, and when it stops.
Column {
    id: ring
    required property PlanForm form
    required property int index
    required property string key
    required property int who
    required property string percent
    required property list<string> groups
    required property int soak
    required property int failures
    required property int results
    required property string problem
    required property string adds
    spacing: 6
    topPadding: 6
    bottomPadding: 8
    component Number: Row {
        id: number
        required property string what
        required property string label
        required property int now
        readonly property var options: ring.form.choices(what, now)
        spacing: 6
        UText {
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            text: number.label
            color: Theme.muted
            wrapMode: Text.NoWrap
        }
        USelect {
            objectName: number.what + ring.index
            width: 94
            model: number.options.map(o => o.text)
            currentIndex: number.options.findIndex(o => o.value === number.now)
            Accessible.name: qsTr("%1, ring %2").arg(number.label).arg(ring.index + 1)
            onActivated: index => ring.form.setNumber(ring.key, number.what, number.options[index].value)
        }
    }
    Row {
        width: parent.width
        spacing: 8
        UText {
            width: 48
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Ring %1").arg(ring.index + 1)
            font.weight: Font.DemiBold
        }
        USelect {
            objectName: "who" + ring.index
            width: 120
            model: [qsTr("Everyone"), qsTr("Percent"), qsTr("Host groups")]
            currentIndex: ring.who
            Accessible.name: qsTr("Who, ring %1").arg(ring.index + 1)
            onActivated: index => ring.form.setWho(ring.key, index)
        }
        UField {
            objectName: "percent" + ring.index
            visible: ring.who === PlanForm.Percent
            width: 56
            text: ring.percent
            wrong: ring.problem !== ""
            Accessible.name: qsTr("Percent, ring %1").arg(ring.index + 1)
            onTextEdited: ring.form.setPercent(ring.key, text)
        }
        UText {
            objectName: "adds" + ring.index
            height: Theme.control
            width: ring.width - x - 40
            verticalAlignment: Text.AlignVCenter
            text: ring.adds !== "" ? qsTr("Adds %1").arg(ring.adds) : ""
            color: Theme.muted
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
        }
        UIconButton {
            objectName: "removeRing" + ring.index
            x: ring.width - width
            enabled: ring.form.rings.count > 1
            text: qsTr("Remove ring %1").arg(ring.index + 1)
            glyph: UIcon.Cancel
            onClicked: ring.form.removeRing(ring.key)
        }
    }
    Flow {
        visible: ring.who === PlanForm.Groups
        x: 56
        width: parent.width - x
        spacing: 2
        Repeater {
            model: ring.form.groups
            UCheck {
                required property string modelData
                objectName: "group" + ring.index + "-" + modelData
                text: modelData
                on: ring.groups.includes(modelData)
                onClicked: ring.form.toggleGroup(ring.key, modelData)
            }
        }
        UText {
            visible: ring.form.groups.length === 0
            text: qsTr("No machine reports a host group.")
            color: Theme.muted
        }
    }
    Flow {
        x: 56
        width: parent.width - x
        spacing: 12
        Number {
            what: "soak"
            label: qsTr("Watch for")
            now: ring.soak
        }
        Number {
            what: "failures"
            label: qsTr("Stop above")
            now: ring.failures
        }
        Number {
            what: "results"
            label: qsTr("after results")
            now: ring.results
        }
    }
    UText {
        objectName: "ringProblem" + ring.index
        visible: text !== ""
        x: 56
        width: parent.width - x
        text: ring.problem
        color: Theme.tones[5]
        font.pixelSize: Theme.small
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
}
