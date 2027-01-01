pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// What happened, newest first: in this session, or as the server recorded it.
Item {
    id: pane
    required property ActivityDesk desk
    function find(): bool {
        if (!seek.visible) {
            return false;
        }
        seek.forceActiveFocus(Qt.ShortcutFocusReason);
        seek.selectAll();
        return true;
    }
    readonly property bool record: desk.view === ActivityDesk.Record
    readonly property bool wide: record && width > 640
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            id: heading
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Activity")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        UChoice {
            id: views
            objectName: "activityViews"
            height: parent.height
            anchors {
                left: heading.right
                leftMargin: 14
            }
            name: qsTr("Show")
            options: [qsTr("This session"), qsTr("Server record")]
            current: pane.desk.view
            onPicked: index => pane.desk.view = index
        }
        UField {
            id: seek
            objectName: "activitySearch"
            anchors {
                left: views.right
                leftMargin: 14
                right: only.left
                rightMargin: 10
                verticalCenter: parent.verticalCenter
            }
            placeholderText: qsTr("Search")
            text: pane.desk.search
            Accessible.name: qsTr("Search the activity")
            onTextEdited: pane.desk.search = text
            Keys.onDownPressed: list.forceActiveFocus(Qt.TabFocusReason)
            Keys.onEscapePressed: pane.desk.search = ""
        }
        UCheck {
            id: only
            objectName: "problemsOnly"
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("Problems only")
            on: pane.desk.problemsOnly
            onClicked: pane.desk.problemsOnly = !pane.desk.problemsOnly
        }
    }
    Item {
        id: source
        visible: pane.record
        anchors.top: header.bottom
        width: parent.width
        height: visible ? 26 : 0
        UText {
            id: whose
            objectName: "source"
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("The server's own record, not verified")
            color: Theme.tones[4]
            font.pixelSize: Theme.small
        }
        UInfo {
            anchors {
                left: whose.right
                leftMargin: 2
                verticalCenter: parent.verticalCenter
            }
            about: qsTr("the server's record")
            words: qsTr("These entries come from the fleet server's database, and nothing proves them: whoever gets into the server can change or remove some. What was done on a machine is also in that machine's own history.")
        }
    }
    Rectangle {
        id: line
        anchors.top: source.bottom
        width: parent.width
        height: pane.record ? 1 : 0     // the tabs have one
        color: Theme.line
    }
    ListView {
        id: list
        objectName: "activity"
        anchors {
            left: parent.left
            right: parent.right
            top: line.bottom
            bottom: foot.visible ? foot.top : parent.bottom
        }
        clip: true
        activeFocusOnTab: true
        keyNavigationEnabled: true
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        model: pane.desk.rows
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Activity")
        T.ScrollBar.vertical: UScroll {}
        delegate: Item {
            id: row
            required property int index
            required property string when
            required property string text
            required property string result
            required property int tone
            required property string details
            readonly property real at: pane.record ? 118 : 72
            readonly property real rest: width - at - 90 - Theme.pad
            width: list.width
            height: Math.max(Theme.slim, said.height + 8, more.visible ? more.height + 8 : 0)
            Accessible.role: Accessible.ListItem
            Accessible.name: [when, result, text, details].filter(s => s !== "").join(", ")
            Rectangle {
                anchors.fill: parent
                visible: list.activeFocus && row.ListView.isCurrentItem
                color: "transparent"
                border {
                    width: 2
                    color: Theme.accent
                }
            }
            UText {
                x: Theme.pad
                y: 5
                text: row.when
                color: Theme.muted
                wrapMode: Text.NoWrap
            }
            UBadge {
                x: row.at + Theme.pad
                y: 4
                visible: row.result !== ""
                text: row.result
                tone: row.tone
            }
            Column {
                id: said
                x: row.at + 90
                y: 4
                width: pane.wide ? row.rest * 0.4 - 12 : row.rest
                UText {
                    width: parent.width
                    text: row.text
                }
                UText {
                    visible: !pane.wide && text !== ""
                    width: parent.width
                    text: row.details
                    color: Theme.muted
                    font.pixelSize: Theme.small
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                }
            }
            UText {
                id: more
                visible: pane.wide
                x: said.x + row.rest * 0.4
                y: 4
                width: row.rest * 0.6
                text: row.details
                color: Theme.muted
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
    UText {
        id: foot
        objectName: "activityNote"
        visible: text !== ""
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 5
        bottomPadding: 6
        anchors.bottom: parent.bottom
        text: pane.desk.note
        color: Theme.muted
        font.pixelSize: Theme.small
    }
    UEmpty {
        objectName: "noActivity"
        anchors.fill: list
        visible: pane.desk.state !== ActivityDesk.Shown
        glyph: pane.desk.state === ActivityDesk.NoMatch ? UIcon.Search : pane.desk.state === ActivityDesk.Failed ? UIcon.Alert : UIcon.Activity
        title: pane.desk.title
        text: pane.desk.words
        action: pane.desk.state === ActivityDesk.NoMatch ? qsTr("Clear filters") : pane.desk.state === ActivityDesk.Failed ? qsTr("Try again") : ""
        onTriggered: pane.desk.state === ActivityDesk.NoMatch ? pane.desk.clearFilters() : pane.desk.retry()
    }
}
