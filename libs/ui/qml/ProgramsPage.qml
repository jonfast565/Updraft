pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// One's own programs, the largest first, and the services one may restart. A scope of its own: its list doesn't take the keys while another page is open.
FocusScope {
    id: view
    required property ProgramsDesk desk
    required property string off                // why there is nothing to show
    readonly property int number: 86
    function find(): void {
        search.forceActiveFocus(Qt.ShortcutFocusReason);
    }
    Binding {
        target: view.desk
        property: "shown"
        value: view.visible
    }
    Row {
        id: head
        x: Theme.pad
        y: 8
        spacing: 8
        UText {
            height: Theme.control
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Programs")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            rightPadding: 8
        }
        UField {
            id: search
            objectName: "programSearch"
            visible: view.desk.programs
            width: 180
            placeholderText: qsTr("Search")
            text: view.desk.search
            Accessible.name: qsTr("Search your programs")
            onTextEdited: view.desk.search = text
            Keys.onEscapePressed: view.desk.search = ""
        }
        USelect {
            objectName: "programSort"
            visible: view.desk.programs
            width: 150
            model: [qsTr("Memory first"), qsTr("Processor first"), qsTr("By name")]
            currentIndex: view.desk.sort
            Accessible.name: qsTr("Order")
            onActivated: index => view.desk.sort = index
        }
    }
    Column {
        id: services
        anchors {
            top: head.bottom
            topMargin: 6
        }
        width: parent.width
        visible: view.desk.services.length > 0
        GroupHeading {
            text: qsTr("Services")
        }
        Repeater {
            model: view.desk.services
            Item {
                id: service
                required property var modelData
                width: services.width
                height: Math.max(Theme.row, lines.height + 8)
                Column {
                    id: lines
                    x: Theme.pad
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - restart.width - 3 * Theme.pad
                    UText {
                        width: parent.width
                        text: service.modelData.title !== "" ? service.modelData.title : service.modelData.name
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                    }
                    UText {
                        width: parent.width
                        text: service.modelData.title !== "" ? service.modelData.name + ", " + service.modelData.state : service.modelData.state
                        font.pixelSize: Theme.small
                        color: Theme.tones[service.modelData.tone]
                    }
                }
                UButton {
                    id: restart
                    objectName: "restart-" + service.modelData.key
                    anchors {
                        right: parent.right
                        rightMargin: Theme.pad
                        verticalCenter: parent.verticalCenter
                    }
                    text: qsTr("Restart…")
                    Accessible.name: qsTr("Restart %1").arg(service.modelData.name)
                    enabled: service.modelData.on
                    why: service.modelData.why
                    onClicked: view.desk.askToRestart(service.modelData.key)
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }
        }
        GroupHeading {
            visible: view.desk.programs
            text: qsTr("Your programs")
        }
    }
    UList {
        id: list
        objectName: "programs"
        anchors {
            top: services.visible ? services.bottom : head.bottom
            topMargin: services.visible ? 0 : 6
            bottom: foot.top
            left: parent.left
            right: parent.right
        }
        visible: view.desk.programs && view.desk.state === ProgramsDesk.Filled
        name: qsTr("Your programs")
        model: view.desk.rows
        chosen: view.desk.chosen
        onPicked: key => view.desk.chosen = key
        delegate: UListRow {
            id: row
            required property string name
            required property string load
            required property string memory
            text: name
            selected: key === view.desk.chosen
            Accessible.name: [name, load === "" ? "" : qsTr("processor %1").arg(load), qsTr("memory %1").arg(memory)].filter(s => s !== "").join(", ")
            tail: Row {
                UText {
                    width: view.number
                    text: row.load
                    horizontalAlignment: Text.AlignRight
                    color: Theme.muted
                    font.pixelSize: Theme.small
                    wrapMode: Text.NoWrap
                }
                UText {
                    width: view.number
                    text: row.memory
                    horizontalAlignment: Text.AlignRight
                    font.pixelSize: Theme.small
                    wrapMode: Text.NoWrap
                }
            }
        }
    }
    UEmpty {
        objectName: "programsEmpty"
        anchors.fill: list
        visible: view.desk.programs && !list.visible
        glyph: view.desk.state === ProgramsDesk.Failed ? UIcon.Alert : UIcon.Search
        title: view.desk.state === ProgramsDesk.Loading ? qsTr("Loading") : view.desk.state === ProgramsDesk.NoMatch ? qsTr("Nothing found") : qsTr("Your programs can’t be read")
        action: view.desk.state === ProgramsDesk.NoMatch ? qsTr("Clear the search") : ""
        onTriggered: view.desk.search = ""
    }
    UEmpty {
        objectName: "programsOff"
        anchors {
            top: head.bottom
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        visible: view.off !== ""
        glyph: UIcon.Activity
        title: view.off
    }
    Column {
        id: foot
        visible: view.off === ""
        anchors {
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        spacing: 6
        bottomPadding: 10
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        UText {
            objectName: "programSaid"
            x: Theme.pad
            width: parent.width - 2 * x
            visible: text !== ""
            text: view.desk.said
            color: Theme.tones[view.desk.saidTone]
        }
        Row {
            x: Theme.pad
            visible: view.desk.programs
            spacing: 6
            UButton {
                objectName: "programEnd"
                text: qsTr("End…")
                enabled: view.desk.whyNot === ""
                why: view.desk.whyNot
                onClicked: view.desk.askToEnd(false)
            }
            UButton {
                objectName: "programKill"
                text: qsTr("Kill…")
                enabled: view.desk.whyNot === ""
                why: view.desk.whyNot
                onClicked: view.desk.askToEnd(true)
            }
            UText {
                objectName: "programWhy"
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                leftPadding: 4
                text: view.desk.whyNot
                color: Theme.muted
                font.pixelSize: Theme.small
            }
        }
    }
    USheet {
        id: sure
        objectName: "programSure"
        title: view.desk.question
        words: view.desk.consequence
        verb: view.desk.verb
        danger: true
        onAccepted: view.desk.confirm()
        onRejected: view.desk.forget()
        Connections {
            target: view.desk
            function onAsked(): void {
                sure.open();
            }
        }
    }
}
