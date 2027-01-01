pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Several machines: a row for each, with what the page shows of it below. Only those on screen are made.
ListView {
    id: view
    required property MachineDetails details
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    cacheBuffer: 0
    model: details.several ? details.rows : null
    T.ScrollBar.vertical: UScroll {}
    Accessible.role: Accessible.List
    Accessible.name: qsTr("The chosen machines")
    delegate: Column {
        id: machine
        required property string key
        required property string text
        required property string line
        required property int tone
        required property bool open
        property MachineDetail one: null
        width: view.width
        Component.onCompleted: one = view.details.take(key)
        Component.onDestruction: {
            page.active = false; // it goes before what it shows
            view.details.release(key);
        }
        UListRow {
            id: row
            objectName: "machine-" + machine.key
            key: machine.key
            width: parent.width
            focusPolicy: Qt.TabFocus
            text: machine.text
            line: machine.line
            tone: machine.tone
            ring: visualFocus
            Accessible.description: machine.open ? qsTr("Open") : qsTr("Closed")
            onClicked: view.details.toggle(machine.key)
            Keys.onReturnPressed: view.details.toggle(machine.key)
            lead: TreeSign {
                plus: !machine.open
                onToggled: view.details.toggle(machine.key)
            }
        }
        StaleNote {
            visible: machine.open && text !== ""
            x: Theme.pad
            width: parent.width - 2 * x
            what: machine.text
            text: machine.one ? machine.one.stale : ""
            onAgain: machine.one.ask()
        }
        Loader {
            id: page
            width: parent.width
            active: machine.open && machine.one !== null
            visible: active
            sourceComponent: Column {
                MachinePart {
                    width: parent.width
                    one: machine.one
                    tab: view.details.tab
                }
                Item {
                    width: parent.width
                    height: 12
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                }
            }
        }
    }
}
