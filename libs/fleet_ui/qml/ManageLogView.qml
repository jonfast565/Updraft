pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

// The machine's log, searched there: the newest lines that match, and all of the one chosen.
Item {
    id: view
    required property ManageLog log
    Flow {
        id: filters
        x: Theme.pad
        y: 10
        width: parent.width - 2 * x
        spacing: 8
        USelect {
            objectName: "logLevel"
            width: 180
            model: view.log.levels
            currentIndex: view.log.level
            Accessible.name: qsTr("Level")
            onActivated: index => view.log.level = index
        }
        USelect {
            objectName: "logTime"
            width: 140
            model: view.log.times
            currentIndex: view.log.time
            Accessible.name: qsTr("How far back")
            onActivated: index => view.log.time = index
        }
        SuggestField {
            objectName: "logSource"
            width: 210
            text: view.log.source
            options: view.log.sources
            placeholder: qsTr("Any source")
            name: qsTr("Source")
            onEdited: text => view.log.source = text
        }
        UField {
            objectName: "logText"
            width: 210
            text: view.log.text
            placeholderText: qsTr("Search")
            Accessible.name: qsTr("Search in the log")
            onTextEdited: view.log.text = text
            Keys.onReturnPressed: view.log.search()
            Keys.onEnterPressed: view.log.search()
        }
        UButton {
            objectName: "logSearch"
            text: qsTr("Search")
            onClicked: view.log.search()
        }
        UCheck {
            objectName: "logFollow"
            height: Theme.control
            text: qsTr("Follow")
            on: view.log.follow
            onClicked: view.log.follow = !view.log.follow
        }
    }
    UWaiting {
        id: waiting
        objectName: "logWaiting"
        anchors {
            top: filters.bottom
            topMargin: 6
            left: parent.left
            right: parent.right
        }
        on: view.log.busy
        name: qsTr("The machine is searching")
    }
    CellTable {
        id: table
        objectName: "logLines"
        anchors {
            top: waiting.bottom
            bottom: foot.top
            left: parent.left
            right: parent.right
        }
        visible: view.log.state === ManageList.Filled
        name: qsTr("Lines of the log, the newest first")
        columns: view.log.columns
        rows: view.log.rows
        chosen: view.log.chosen
        sortable: false
        toned: 1
        onPicked: key => view.log.choose(key)
    }
    UEmpty {
        objectName: "logEmpty"
        anchors.fill: table
        visible: view.log.state !== ManageList.Filled && view.log.state !== ManageList.Loading
        glyph: view.log.state === ManageList.Failed ? UIcon.Alert : UIcon.Search
        title: view.log.state === ManageList.Failed ? qsTr("The log can’t be shown") : view.log.nothing
        text: view.log.state === ManageList.Failed ? view.log.note : ""
    }
    Column {
        objectName: "logSearching"
        anchors.centerIn: table
        width: Math.min(300, table.width - 32)
        visible: view.log.state === ManageList.Loading
        spacing: 8
        UText {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Searching")
            font.weight: Font.DemiBold
        }
        UBar {
            objectName: "logProgress"
            width: parent.width
            opacity: view.log.progress < 0 ? 0 : 1
            Accessible.ignored: view.log.progress < 0
            value: Math.max(0, view.log.progress)
            name: qsTr("Searched")
        }
        UText {
            objectName: "logReached"
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: view.log.reached
            color: Theme.muted
        }
        UButton {
            objectName: "logFinish"
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Stop")
            onClicked: view.log.finish()
        }
    }
    Column {
        id: foot
        anchors {
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        spacing: 6
        bottomPadding: height > 1 ? 8 : 0
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        USelectable {
            objectName: "logAbout"
            x: Theme.pad
            width: parent.width - 2 * x
            visible: text !== ""
            height: Math.min(implicitHeight, 110)
            clip: true
            text: view.log.about
            wrapMode: TextEdit.Wrap
            font.family: Theme.mono
            font.pixelSize: Theme.small
            Accessible.name: qsTr("The whole line: %1").arg(text)
        }
        Row {
            x: Theme.pad
            visible: view.log.state === ManageList.Filled && view.log.note !== ""
            spacing: 10
            UText {
                objectName: "logNote"
                height: Theme.control
                verticalAlignment: Text.AlignVCenter
                text: view.log.note
                font.pixelSize: Theme.small
                color: Theme.muted
            }
            UButton {
                objectName: "logMore"
                visible: view.log.more
                text: qsTr("Show more")
                onClicked: view.log.showMore()
            }
        }
    }
}
