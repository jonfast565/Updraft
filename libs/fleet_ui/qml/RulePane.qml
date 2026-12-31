pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Forms

// One rule: what it asks, who fails it, who may, and how it went.
Item {
    id: pane
    required property ComplianceDesk desk
    readonly property bool failing: desk.view === ComplianceDesk.Failing
    readonly property bool excepted: desk.view === ComplianceDesk.Excepted
    readonly property string why: failing && desk.whyNotAct === "" ? desk.whyNotExcept : failing ? desk.whyNotAct : excepted && desk.excepted.count > 0 ? desk.whyNotEnd : desk.whyNot
    component Off: UText {
        width: parent?.width ?? 0
        visible: text !== ""
        color: Theme.muted
        font.pixelSize: Theme.small
    }
    Column {
        id: head
        visible: pane.desk.chosen !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        Item {
            width: parent.width
            height: Math.max(called.height, tools.height)
            UText {
                id: called
                objectName: "ruleName"
                width: parent.width - tools.width - 12
                anchors.verticalCenter: parent.verticalCenter
                text: pane.desk.name
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Row {
                id: tools
                anchors.right: parent.right
                spacing: 6
                UButton {
                    objectName: "editRule"
                    text: qsTr("Edit…")
                    Accessible.name: qsTr("Edit this rule")
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.edit()
                }
                UButton {
                    objectName: "deleteRule"
                    text: qsTr("Delete rule…")
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.remove()
                }
            }
        }
        USelectable {
            objectName: "condition"
            width: parent.width
            text: pane.desk.condition
            font.family: Theme.mono
            font.pixelSize: Theme.small
            color: Theme.muted
            activeFocusOnTab: false
            wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
        }
        Item {
            width: parent.width
            height: Math.max(counted.height, legend.height)
            UText {
                id: counted
                objectName: "counts"
                anchors.verticalCenter: parent.verticalCenter
                text: pane.desk.counts
            }
            UInfo {
                id: legend
                anchors {
                    left: counted.right
                    leftMargin: 2
                    verticalCenter: parent.verticalCenter
                }
                about: qsTr("these figures")
                article: "compliance-rules"
                words: qsTr("Unknown: the machine has not reported what the rule checks. Excepted: it fails, but is allowed to until a set day. Both count as not passing.")
            }
        }
        UChoice {
            objectName: "ruleViews"
            beyond: Theme.pad
            x: -8
            name: qsTr("Show")
            options: pane.desk.views
            current: pane.desk.view
            onPicked: index => pane.desk.view = index
        }
        Flow {
            visible: pane.failing
            width: parent.width
            spacing: 8
            UButton {
                objectName: "runFix"
                visible: pane.desk.fixable
                kind: "main"
                text: pane.desk.fixText
                enabled: pane.desk.whyNotAct === ""
                why: pane.desk.whyNotAct
                onClicked: pane.desk.runFix()
            }
            UButton {
                objectName: "sendToFailing"
                kind: pane.desk.fixable ? "plain" : "main"
                text: pane.desk.sendText
                enabled: pane.desk.whyNotAct === ""
                why: pane.desk.whyNotAct
                onClicked: pane.desk.send()
            }
            UButton {
                objectName: "except"
                text: pane.desk.exceptText
                Accessible.name: qsTr("Allow the ticked machines to fail this rule for a while")
                enabled: pane.desk.whyNotExcept === ""
                why: pane.desk.whyNotExcept
                onClicked: pane.desk.except()
            }
        }
        UButton {
            objectName: "endException"
            visible: pane.excepted && pane.desk.excepted.count > 0
            text: pane.desk.endText
            enabled: pane.desk.whyNotEnd === ""
            why: pane.desk.whyNotEnd
            onClicked: pane.desk.endException()
        }
        Off {
            objectName: "ruleWhyNot"
            text: pane.why
        }
    }
    Rectangle {
        id: line
        visible: head.visible
        anchors {
            top: head.bottom
            topMargin: 8
        }
        width: parent.width
        height: 1
        color: Theme.line
    }
    component Machines: RuleMachines {
        anchors {
            left: parent.left
            right: parent.right
            top: line.bottom
            bottom: parent.bottom
        }
        onToggled: key => pane.desk.tick(key)
        onOpened: key => pane.desk.openMachine(key)
    }
    Machines {
        objectName: "failing"
        visible: head.visible && pane.failing
        name: qsTr("Machines that fail this rule")
        model: pane.desk.failing
    }
    Machines {
        objectName: "excepted"
        visible: head.visible && pane.excepted
        name: qsTr("Machines excepted from this rule")
        model: pane.desk.excepted
    }
    UText {
        objectName: "nobody"
        x: Theme.pad
        anchors {
            top: line.bottom
            topMargin: 10
        }
        visible: head.visible && (pane.failing && pane.desk.failing.count === 0 || pane.excepted && pane.desk.excepted.count === 0)
        text: pane.failing ? qsTr("No machine fails this rule.") : qsTr("No machine is excepted.")
        color: Theme.muted
    }
    Flickable {
        id: past
        visible: head.visible && pane.desk.view === ComplianceDesk.History
        anchors {
            left: parent.left
            right: parent.right
            top: line.bottom
            bottom: parent.bottom
        }
        clip: true
        contentHeight: all.height + 12
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: past.width
            topPadding: 10
            spacing: 8
            UText {
                objectName: "historyWords"
                x: Theme.pad
                visible: text !== ""
                text: pane.desk.historyWords
                color: Theme.muted
            }
            Chart {
                id: chart
                objectName: "ruleHistory"
                visible: points.length > 1
                x: Theme.pad
                width: parent.width - 2 * x
                height: 110
                points: pane.desk.points
                name: qsTr("Machines that pass")
                unit: "%"
                high: 100
                gap: 129600
                color: Theme.accent
                floor: Theme.line
                Accessible.role: Accessible.Graphic
                Accessible.name: summary
                HoverHandler {
                    id: at
                }
                UTip {
                    shown: at.hovered
                    text: chart.textAt(at.point.position.x)
                }
            }
            Column {
                width: parent.width
                Repeater {
                    model: pane.desk.days
                    UFact {
                        required name
                        required value
                        required property string key
                        width: past.width
                    }
                }
            }
        }
    }
    UEmpty {
        objectName: "noRules"
        anchors.fill: parent
        visible: pane.desk.chosen === ""
        glyph: pane.desk.state === ComplianceDesk.NoMatch ? UIcon.Search : pane.desk.state === ComplianceDesk.Failed ? UIcon.Alert : UIcon.Shield
        title: pane.desk.title
        text: pane.desk.words
        action: pane.desk.state === ComplianceDesk.NoMatch ? qsTr("Clear search") : pane.desk.state === ComplianceDesk.Failed ? qsTr("Try again") : pane.desk.state === ComplianceDesk.Empty && pane.desk.whyNot === "" ? qsTr("Add rule…") : ""
        onTriggered: pane.desk.state === ComplianceDesk.NoMatch ? pane.desk.search = "" : pane.desk.state === ComplianceDesk.Failed ? pane.desk.retry() : pane.desk.add()
    }
}
