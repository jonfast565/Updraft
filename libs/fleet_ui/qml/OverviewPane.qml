pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Catalog
import Updraft.Fleet.Forms

Item {
    id: pane
    required property ConsoleDesk desk
    readonly property OverviewModel facts: desk.overview
    readonly property bool wide: width >= 720
    component Figure: T.AbstractButton {
        id: figure
        property string figures
        property int tone: 1
        width: pane.width / 4
        height: 56
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        Keys.onReturnPressed: event => {
            if (!event.isAutoRepeat) {
                click();
            }
        }
        Keys.onEnterPressed: event => {
            if (!event.isAutoRepeat) {
                click();
            }
        }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("%1: %2").arg(text).arg(figures)
        contentItem: Item {
            Column {
                x: Theme.pad
                width: parent.width - 2 * x
                anchors.verticalCenter: parent.verticalCenter
                UText {
                    text: figure.figures
                    font.pixelSize: Theme.display
                    font.weight: Font.DemiBold
                    color: figure.tone > 1 ? Theme.tones[figure.tone] : Theme.ink
                    wrapMode: Text.NoWrap
                }
                UText {
                    width: parent.width
                    text: figure.text
                    font.pixelSize: Theme.small
                    color: Theme.muted
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
            }
        }
        background: Rectangle {
            color: figure.hovered ? Theme.hover : "transparent"
            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: Theme.line
            }
            UFocus {
                anchors.margins: 0
                shown: figure.visualFocus
            }
        }
    }
    Row {
        id: tiles
        Figure {
            objectName: "online"
            text: qsTr("Online")
            figures: qsTr("%1 of %2").arg(pane.facts.online).arg(pane.facts.total)
            onClicked: pane.desk.showMachines("Online")
        }
        Figure {
            objectName: "needing"
            text: qsTr("Need attention")
            figures: pane.facts.needing
            tone: pane.facts.needing > 0 ? 4 : 1
            onClicked: pane.desk.showMachines("Attention")
        }
        Figure {
            objectName: "compliant"
            text: qsTr("Compliant")
            figures: pane.facts.compliance
            onClicked: pane.desk.place = ConsoleDesk.Compliance
        }
        Figure {
            objectName: "waiting"
            text: qsTr("Commands in progress")
            figures: pane.facts.waiting
            onClicked: pane.desk.showCommands()
        }
    }
    // Every part of this page ends with a line, so none begins with one.
    Rectangle {
        id: under
        anchors.top: tiles.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    Item {
        id: ending
        anchors.top: under.bottom
        width: parent.width
        height: note.visible ? note.height + 14 : 0
        Rectangle {
            visible: note.visible
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
        ToneNote {
            id: note
            objectName: "certificatesEnding"
            x: Theme.pad
            y: 7
            width: parent.width - 2 * x
            text: pane.facts.warnings
            tone: pane.facts.warningTone
        }
    }
    Item {
        id: rootKept
        anchors.top: ending.bottom
        width: parent.width
        height: visible ? lines.height + 14 : 0
        visible: pane.desk.savedRoot.text !== ""
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
        SavedRootNote {
            id: lines
            x: Theme.pad
            y: 7
            width: parent.width - 2 * x
            root: pane.desk.savedRoot
        }
    }
    Item {
        id: newer
        anchors.top: rootKept.bottom
        width: parent.width
        height: news.visible ? news.height + 14 : 0
        Rectangle {
            visible: news.visible
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
        ToneNote {
            id: news
            objectName: "newerConsole"
            x: Theme.pad
            y: 7
            width: parent.width - 2 * x - whyNews.width - 4
            text: pane.facts.news
            tone: 1
        }
        UInfo {
            id: whyNews
            visible: news.visible
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: news.verticalCenter
            }
            about: qsTr("the newer version")
            words: qsTr("With Updraft's agent on this computer it installs by itself once Updraft Fleet is closed. Quit it from the tray, too. Without an agent, install it as you did the first time.")
        }
    }
    UListRow {
        id: software
        key: "software"
        objectName: "softwareWaiting"
        anchors.top: newer.bottom
        width: parent.width
        height: visible ? implicitHeight : 0
        visible: text !== ""
        focusPolicy: Qt.StrongFocus
        ring: visualFocus
        text: pane.desk.software.assigned.waitingText
        end: qsTr("Show")
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Accessible.role: Accessible.Button
        onClicked: {
            pane.desk.software.view = SoftwareDesk.Assigned;
            pane.desk.place = ConsoleDesk.Software;
        }
        UFocus {
            shown: software.visualFocus
        }
    }
    HelpList {
        id: help
        objectName: "help"
        board: pane.desk.help
        anchors.top: software.bottom
        width: parent.width
        most: Math.round(pane.height * 0.25)
    }
    AlertsList {
        id: alerts
        objectName: "alerts"
        desk: pane.desk.alerts
        anchors.top: help.bottom
        width: parent.width
        most: Math.round(pane.height * 0.4)
        onMachineAsked: machine => pane.desk.openMachine(machine)
    }
    Item {
        id: begin
        anchors.top: alerts.bottom
        width: parent.width
        height: visible ? steps.y + steps.height : 0
        visible: pane.desk.steps.shown
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
        GroupHeading {
            id: beginHeading
            y: 4
            text: qsTr("To begin")
        }
        UButton {
            objectName: "hideSteps"
            anchors {
                right: parent.right
                rightMargin: 6
            }
            y: 2
            kind: "quiet"
            text: qsTr("Hide")
            Accessible.name: qsTr("Hide what is to do to begin")
            onClicked: pane.desk.hideSteps(true)
        }
        Column {
            id: steps
            anchors {
                left: parent.left
                right: parent.right
                top: beginHeading.bottom
                topMargin: 2
            }
            Repeater {
                model: pane.desk.steps.rows
                UListRow {
                    id: step
                    required text
                    required line
                    required property bool done
                    required property string topic
                    objectName: "step-" + key
                    width: parent?.width ?? 0
                    tone: line === "" ? 1 : 4
                    end: done ? qsTr("Done") : ""
                    focusPolicy: Qt.StrongFocus
                    ring: visualFocus
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    Accessible.role: Accessible.Button
                    onClicked: pane.desk.takeStep(key)
                    tail: UIconButton {
                        objectName: "stepHelp-" + step.key
                        visible: HelpDoor.there
                        text: qsTr("Help: %1").arg(step.text)
                        glyph: UIcon.Help
                        onClicked: HelpDoor.open(step.topic)
                    }
                    UFocus {
                        shown: step.visualFocus
                    }
                }
            }
        }
    }
    Item {
        id: rule
        anchors.top: begin.bottom
    }
    Item {
        id: attention
        anchors {
            left: parent.left
            top: rule.bottom
            bottom: pane.wide ? parent.bottom : undefined
        }
        width: pane.wide ? across.size : parent.width
        height: down.size
        GroupHeading {
            id: heading
            text: qsTr("Needs attention")
        }
        UList {
            objectName: "attention"
            anchors {
                left: parent.left
                right: parent.right
                top: heading.bottom
                bottom: parent.bottom
            }
            name: qsTr("Needs attention")
            model: pane.facts.attention
            onPicked: key => {
                if (keyed) {
                    chosen = key;
                } else {
                    pane.desk.openMachine(key);
                }
            }
            Keys.onReturnPressed: {
                if (chosen !== "") {
                    pane.desk.openMachine(chosen);
                }
            }
            delegate: UListRow {
                required property string name
                required property string reason
                required tone
                text: name
                line: reason
                selected: key === (ListView.view as UList)?.chosen && ring
            }
        }
        UText {
            x: Theme.pad
            anchors.top: heading.bottom
            visible: pane.facts.needing === 0
            text: pane.facts.total > 0 ? qsTr("Nothing needs you.") : qsTr("No machines yet.")
            color: Theme.muted
        }
    }
    Rectangle {
        x: pane.wide ? attention.width : 0
        y: pane.wide ? rule.y : attention.y + attention.height
        width: pane.wide ? 1 : parent.width
        height: pane.wide ? parent.height - y : 1
        color: Theme.line
    }
    UGrip {
        id: across
        objectName: "attentionEdge"
        visible: pane.wide
        y: rule.y
        height: parent.height - y
        keptAs: "overview-attention"
        about: qsTr("Width of what needs attention")
        at: attention.width
        standard: pane.width / 2
        least: 200
        most: Math.max(standard, pane.width - 220)
    }
    UGrip {
        id: down
        objectName: "attentionEdgeFlat"
        visible: !pane.wide
        flat: true
        keptAs: "overview-attention-height"
        about: qsTr("Height of what needs attention")
        at: attention.y + attention.height
        standard: (pane.height - rule.y) / 2
        least: 70
        most: Math.max(standard, pane.height - rule.y - 70)
    }
    Flickable {
        id: versions
        anchors {
            left: pane.wide ? attention.right : parent.left
            leftMargin: pane.wide ? 1 : 0
            right: parent.right
            top: pane.wide ? rule.bottom : attention.bottom
            topMargin: pane.wide ? 0 : 1
            bottom: parent.bottom
        }
        clip: true
        contentHeight: more.height + 12
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: more
            width: versions.width
            GroupHeading {
                text: qsTr("Versions")
            }
            UText {
                x: Theme.pad
                visible: pane.facts.versions.count === 0
                text: qsTr("No software reported yet.")
                color: Theme.muted
            }
            Repeater {
                model: pane.facts.versions
                VersionsRow {
                    width: more.width
                }
            }
            GroupHeading {
                visible: passed.visible
                text: qsTr("Checks passed")
            }
            Chart {
                id: passed
                visible: points.length > 1
                x: Theme.pad
                width: parent.width - 2 * x
                height: 72
                points: pane.facts.days
                name: qsTr("Checks passed")
                unit: "%"
                high: 100
                color: Theme.accent
                floor: Theme.line
                Accessible.role: Accessible.Graphic
                Accessible.name: summary
                HoverHandler {
                    id: pointer
                }
                UTip {
                    shown: pointer.hovered
                    text: passed.textAt(pointer.point.position.x)
                }
            }
        }
    }
}
