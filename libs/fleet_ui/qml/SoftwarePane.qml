pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// One product: how many machines have which version, newest first.
Item {
    id: pane
    required property SoftwareDesk desk
    Flickable {
        id: flick
        visible: pane.desk.state === SoftwareDesk.Shown
        anchors.fill: parent
        contentHeight: all.height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            x: Theme.pad
            width: flick.width - 2 * x
            topPadding: 10
            spacing: 8
            UText { objectName: "productName"; width: parent.width; text: pane.desk.chosen; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
            UText { objectName: "productLine"; width: parent.width; text: pane.desk.line }
            UText { objectName: "vendor"; width: parent.width; visible: text !== ""; text: pane.desk.vendor; color: Theme.muted }
            UButton { objectName: "sendUpdate"; kind: "main"; text: qsTr("Send update…"); Accessible.name: qsTr("Send an update of %1").arg(pane.desk.chosen); enabled: pane.desk.whyNot === ""; why: pane.desk.whyNot; onClicked: pane.desk.push() }
            UText { objectName: "whyNot"; width: parent.width; visible: text !== ""; text: pane.desk.whyNot; color: Theme.muted; font.pixelSize: Theme.small }
            Column {
                x: -Theme.pad
                width: flick.width
                GroupHeading { text: qsTr("Versions") }
                Repeater {
                    model: pane.desk.versions
                    Item {
                        id: row
                        required property string version
                        required property int machines
                        required property double share
                        required property string note
                        readonly property string said: machines === 1 ? qsTr("1 machine") : qsTr("%1 machines").arg(machines)
                        width: flick.width
                        height: Theme.row
                        Accessible.role: Accessible.StaticText
                        Accessible.name: [version, said, note].filter(s => s !== "").join(", ")
                        UText { id: number; x: Theme.pad; y: 6; width: parent.width * 0.6 - x; text: row.note === "" ? row.version : qsTr("%1, %2").arg(row.version).arg(row.note); font.weight: Font.DemiBold; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                        UText { anchors { right: parent.right; rightMargin: Theme.pad } y: 6; text: qsTr("%1, %2%").arg(row.said).arg(Math.round(row.share * 100)); color: Theme.muted; wrapMode: Text.NoWrap }
                        Rectangle { x: Theme.pad; anchors { top: number.bottom; topMargin: 4 } width: Math.max(2, (parent.width - 2 * x) * row.share); height: 4; color: Theme.accent }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
                    }
                }
            }
        }
    }
    UEmpty { objectName: "noSoftware"; anchors.fill: parent; visible: !flick.visible; title: pane.desk.title; text: pane.desk.words }
}
