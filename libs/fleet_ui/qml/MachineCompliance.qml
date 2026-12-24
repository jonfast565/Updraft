pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What each rule found on this machine, failures first.
Column {
    id: view
    required property MachineDetail one
    UText { visible: view.one.findings.count === 0; x: Theme.pad; topPadding: 10; text: view.one.known ? qsTr("No rule applies.") : qsTr("Loading"); color: Theme.muted }
    Repeater {
        model: view.one.findings
        Item {
            id: finding
            required property string rule
            required property string result
            required property int tone
            required property string evidence
            width: view.width
            height: words.height + 12
            Accessible.role: Accessible.ListItem
            Accessible.name: [finding.rule, finding.result, finding.evidence].join(", ")
            Column {
                id: words
                x: Theme.pad
                y: 6
                width: parent.width - 2 * x
                Item {
                    width: parent.width
                    height: Math.max(said.height, 18)
                    UText { id: said; width: parent.width - badge.width - 10; text: finding.rule; font.weight: Font.DemiBold; wrapMode: Text.WrapAtWordBoundaryOrAnywhere }
                    UBadge { id: badge; anchors.right: parent.right; text: finding.result; tone: finding.tone }
                }
                USelectable { width: parent.width; visible: text !== ""; text: finding.evidence; font.pixelSize: Theme.small; color: Theme.muted; activeFocusOnTab: false; wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
        }
    }
}
