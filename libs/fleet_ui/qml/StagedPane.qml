pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// One staged rollout: where it stands, its rings, and the one thing to do now.
Item {
    id: pane
    required property StagedDesk desk
    Flickable {
        anchors.fill: parent
        visible: pane.desk.chosen !== ""
        contentHeight: all.height + 16
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            x: Theme.pad
            width: parent.width - 2 * x
            topPadding: 10
            spacing: 8
            UText {
                objectName: "planTitle"
                width: parent.width
                text: pane.desk.name
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            UText {
                width: parent.width
                visible: text !== ""
                text: pane.desk.change
                color: Theme.muted
            }
            UBadge {
                objectName: "phase"
                text: pane.desk.phase
                tone: pane.desk.tone
            }
            UText {
                objectName: "reason"
                width: parent.width
                visible: text !== ""
                text: pane.desk.reason
            }
            Repeater {
                model: pane.desk.notes
                UText {
                    required property string modelData
                    width: all.width
                    text: modelData
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
            }
            Flow {
                width: parent.width
                spacing: 8
                UButton {
                    objectName: "sign"
                    visible: text !== ""
                    kind: pane.desk.overrides ? "plain" : "main"
                    text: pane.desk.approve
                    enabled: pane.desk.whyNotApprove === ""
                    why: pane.desk.whyNotApprove
                    onClicked: pane.desk.askToApprove()
                }
                UButton {
                    objectName: "stagedResults"
                    text: qsTr("Results")
                    onClicked: pane.desk.showResults()
                }
                UButton {
                    id: more
                    objectName: "more"
                    kind: "quiet"
                    text: qsTr("More")
                    menu: true
                    Accessible.role: Accessible.ButtonMenu
                    onClicked: others.popup(more, 0, more.height + 2)
                    UMenu {
                        id: others
                        readonly property bool may: pane.desk.whyNot === ""
                        UMenuItem {
                            objectName: "edit"
                            text: qsTr("Edit…")
                            enabled: others.may && pane.desk.mayEdit
                            why: others.may ? qsTr("A ring is approved already.") : pane.desk.whyNot
                            onTriggered: pane.desk.edit()
                        }
                        UMenuItem {
                            objectName: "publish"
                            text: qsTr("Publish again")
                            enabled: others.may && pane.desk.mayPublish
                            why: others.may ? qsTr("It is not published from here.") : pane.desk.whyNot
                            onTriggered: pane.desk.publishAgain()
                        }
                        UMenuItem {
                            objectName: "recall"
                            text: pane.desk.recall !== "" ? pane.desk.recall : qsTr("Recall…")
                            enabled: others.may && pane.desk.recall !== ""
                            why: others.may ? qsTr("Only a halted version.") : pane.desk.whyNot
                            onTriggered: pane.desk.askToRecall()
                        }
                        UMenuItem {
                            objectName: "rollBack"
                            text: pane.desk.rollBack !== "" ? pane.desk.rollBack : qsTr("Roll back…")
                            enabled: others.may && pane.desk.rollBack !== ""
                            why: others.may ? qsTr("Only a halted version.") : pane.desk.whyNot
                            onTriggered: pane.desk.askToRollBack()
                        }
                        UMenuItem {
                            objectName: "delete"
                            text: qsTr("Delete…")
                            enabled: others.may
                            why: pane.desk.whyNot
                            onTriggered: pane.desk.remove()
                        }
                    }
                }
            }
            UText {
                objectName: "whyNotApprove"
                width: parent.width
                visible: pane.desk.approve !== "" && text !== "" && text !== pane.desk.reason
                text: pane.desk.whyNotApprove
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Item {
                id: table
                readonly property real first: width - 4 * 66 - Theme.pad
                x: -Theme.pad
                width: parent.width + 2 * Theme.pad
                height: rows.height
                Column {
                    id: rows
                    width: parent.width
                    Row {
                        height: 24
                        Item {
                            width: table.first
                            height: 1
                        }
                        Repeater {
                            model: [qsTr("Healthy"), qsTr("Failed"), qsTr("Refused"), qsTr("Waiting")]
                            Cell {
                                required property string modelData
                                text: modelData
                                font.weight: Font.DemiBold
                                color: Theme.muted
                            }
                        }
                    }
                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Repeater {
                        model: pane.desk.rings
                        Item {
                            id: ring
                            required property int index
                            required property string name
                            required property string stands
                            required property int tone
                            required property string healthy
                            required property string failed
                            required property string refused
                            required property string waiting
                            required property string soak
                            required property string guard
                            objectName: "ring" + index
                            width: rows.width
                            height: said.height + 12
                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("%1, %2. Healthy %3, failed %4, refused %5, waiting %6").arg(name).arg(stands).arg(healthy).arg(failed).arg(refused).arg(waiting)
                            Column {
                                id: said
                                x: Theme.pad
                                y: 6
                                width: table.first - 8 - x
                                UText {
                                    width: parent.width
                                    text: ring.name
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    wrapMode: Text.NoWrap
                                }
                                UBadge {
                                    text: ring.stands
                                    tone: ring.tone
                                }
                                UText {
                                    width: parent.width
                                    text: ring.soak + ". " + ring.guard
                                    color: Theme.muted
                                    font.pixelSize: Theme.small
                                }
                            }
                            Row {
                                x: table.first
                                y: 6
                                Cell {
                                    text: ring.healthy
                                }
                                Cell {
                                    text: ring.failed
                                    color: Number(ring.failed) > 0 ? Theme.tones[5] : Theme.ink
                                }
                                Cell {
                                    text: ring.refused
                                }
                                Cell {
                                    text: ring.waiting
                                }
                            }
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
    }
    component Cell: UText {
        width: 66
        horizontalAlignment: Text.AlignRight
        wrapMode: Text.NoWrap
        elide: Text.ElideRight
    }
    UEmpty {
        objectName: "noStaged"
        anchors.fill: parent
        visible: pane.desk.chosen === ""
        glyph: UIcon.Rollout
        title: qsTr("No staged rollouts")
        text: qsTr("Give a version or a script to a few machines first.")
        action: pane.desk.whyNot === "" ? qsTr("New staged rollout…") : ""
        onTriggered: pane.desk.create()
    }
}
