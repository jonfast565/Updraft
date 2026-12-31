pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

Item {
    id: view
    required property HistoryModel history
    function find(): void {
        header.find();
    }
    ListHeader {
        id: header
        width: parent.width
        name: qsTr("Search history")
        fieldName: "historySearch"
        search: view.history.search
        onSought: text => view.history.search = text
        onDown: rows.forceActiveFocus(Qt.TabFocusReason)
    }
    UChoice {
        id: filter
        objectName: "filter"
        anchors {
            left: parent.left
            leftMargin: Theme.pad - 8
            top: header.bottom
        }
        name: qsTr("Show")
        options: [qsTr("Installs"), qsTr("Problems"), qsTr("Everything")]
        current: view.history.show
        onPicked: index => view.history.show = index
    }
    UList {
        id: rows
        objectName: "entries"
        anchors {
            left: parent.left
            right: parent.right
            top: filter.bottom
            topMargin: 4
            bottom: older.top
        }
        name: qsTr("History")
        model: view.history
        chosen: view.history.current
        onPicked: key => view.history.current = key
        section.property: "day"
        section.delegate: GroupHeading {
            required property string section
            text: section
        }
        delegate: UListRow {
            required property string title
            required property string result
            required property string time
            required tone
            text: title
            line: result
            end: time
            selected: key === view.history.current
        }
    }
    Item {
        id: older
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        height: view.history.hasOlder ? 36 : 0
        visible: view.history.hasOlder
        UButton {
            objectName: "older"
            anchors.centerIn: parent
            kind: "quiet"
            text: qsTr("Show older")
            onClicked: view.history.loadOlder()
        }
    }
    Column {
        anchors.centerIn: parent
        visible: view.history.count === 0
        spacing: 8
        UText {
            anchors.horizontalCenter: parent.horizontalCenter
            text: view.history.anything ? qsTr("Nothing matches") : qsTr("Nothing has happened yet")
            color: Theme.muted
        }
        UButton {
            objectName: "allHistory"
            anchors.horizontalCenter: parent.horizontalCenter
            kind: "quiet"
            visible: view.history.anything
            text: qsTr("Show everything")
            onClicked: view.history.showAll()
        }
    }
}
