pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The server's open alerts, and whom nobody is told about. It takes no room while there is neither.
Item {
    id: list
    required property AlertsDesk desk
    property real most: 200
    signal machineAsked(string machine)
    visible: desk.shown
    height: visible ? body.y + body.height : 0
    Item {
        id: head
        width: parent.width
        height: Theme.control + 4
        GroupHeading {
            id: heading
            anchors.verticalCenter: parent.verticalCenter
            topPadding: 0
            bottomPadding: 0
            text: list.desk.title
        }
        UButton {
            objectName: "acknowledgeAll"
            anchors {
                right: parent.right
                rightMargin: Theme.pad - 7
                verticalCenter: parent.verticalCenter
            }
            visible: list.desk.fresh > 1
            kind: "quiet"
            text: qsTr("Acknowledge all %1").arg(list.desk.fresh)
            enabled: list.desk.whyNot === ""
            why: list.desk.whyNot
            onClicked: list.desk.acknowledgeAll()
        }
    }
    Rectangle {
        z: 1
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    Column {
        id: body
        anchors.top: head.bottom
        width: parent.width
        bottomPadding: open.visible ? 0 : 7
        ToneNote {
            objectName: "alertsNote"
            x: Theme.pad
            width: parent.width - 2 * x
            text: list.desk.note
            tone: 5
        }
        UList {
            id: open
            objectName: "openAlerts"
            visible: count > 0
            bottomMargin: 0
            width: parent.width
            height: Math.min(contentHeight, Math.max(Theme.row * 2, list.most))
            name: qsTr("Open alerts")
            model: list.desk.rows
            onPicked: key => {
                chosen = key;
                if (!keyed) {
                    go(key);
                }
            }
            function go(key: string): void {
                const row = list.desk.rows.rowOf(key);
                if (row >= 0) {
                    list.machineAsked((itemAtIndex(row) as AlertRow)?.machine ?? "");
                }
            }
            Keys.onReturnPressed: {
                if (chosen !== "") {
                    go(chosen);
                }
            }
            delegate: AlertRow {
                desk: list.desk
                selected: key === (ListView.view as UList)?.chosen && ring
            }
        }
        Repeater {
            model: list.desk.silences
            UListRow {
                id: hushed
                required text
                required line
                width: list.width
                Accessible.role: Accessible.StaticText
                tail: UButton {
                    objectName: "tellAgain-" + hushed.key
                    kind: "quiet"
                    text: qsTr("Tell again")
                    Accessible.name: qsTr("Tell again. %1").arg(hushed.text)
                    enabled: list.desk.whyNot === ""
                    why: list.desk.whyNot
                    onClicked: list.desk.tellAgain(hushed.key)
                }
            }
        }
    }
    USheet {
        id: sheet
        objectName: "silenceSheet"
        title: qsTr("Silence %1").arg(list.desk.silencing)
        words: qsTr("Alerts are still raised and shown here. No mail and no webhook tells about them.")
        verb: qsTr("Silence")
        first: whom
        onAccepted: list.desk.silence(whom.currentIndex, span.currentIndex)
        Connections {
            target: list.desk
            function onSilenceAsked(): void {
                whom.currentIndex = 0;
                span.currentIndex = 1;
                sheet.open();
            }
        }
        FormField {
            width: parent.width
            label: qsTr("What")
            USelect {
                id: whom
                objectName: "silenceWhom"
                width: parent.width
                model: list.desk.whom
                Accessible.name: qsTr("What is silenced")
            }
        }
        FormField {
            width: parent.width
            label: qsTr("For")
            USelect {
                id: span
                objectName: "silenceFor"
                width: parent.width
                model: list.desk.spans
                Accessible.name: qsTr("For how long")
            }
        }
    }
}
