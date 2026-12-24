pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Software to look through: search, a filter, and the same packages as icons or as a list.
Item {
    id: view
    required property SoftwareShelf shelf
    property string title
    property string emptyTitle
    property string emptyText
    property string emptyAction
    property string failedText
    property bool wide: false              // the other filters are open; they stay while one is set
    readonly property bool filtering: wide || shelf.narrowed > 0
    property alias tools: extra.data       // at the right end of the top line
    signal opened(string key)
    signal emptyTriggered
    signal retried
    function find(): void {
        search.forceActiveFocus(Qt.ShortcutFocusReason);
        search.selectAll();
    }
    function begin(): void { grid.forceActiveFocus(Qt.TabFocusReason); }

    Item {
        id: header
        width: parent.width
        height: Theme.header + (view.filtering ? Theme.control + 8 : 0)
        component Filter: USelect {
            id: select
            property int chosen: 0
            currentIndex: chosen
            // choosing breaks the binding, and new names set it back
            Connections {
                target: view.shelf
                function onAskedChanged(): void { select.currentIndex = select.chosen; }
                function onFiltersChanged(): void { Qt.callLater(() => select.currentIndex = select.chosen); }
            }
        }
        Item { id: line; width: parent.width; height: Theme.header }
        UText { id: heading; x: Theme.pad; anchors.verticalCenter: line.verticalCenter; text: view.title; font.pixelSize: Theme.title; font.weight: Font.Bold; wrapMode: Text.NoWrap; Accessible.role: Accessible.Heading; Accessible.name: text }
        UField {
            id: search
            objectName: "softwareSearch"
            anchors { left: heading.right; leftMargin: 14; right: what.left; rightMargin: 6; verticalCenter: line.verticalCenter }
            placeholderText: qsTr("Search")
            text: view.shelf.search
            Accessible.name: qsTr("Search software")
            onTextEdited: view.shelf.search = text
            Keys.onDownPressed: grid.forceActiveFocus(Qt.TabFocusReason)
            Keys.onEscapePressed: view.shelf.search = ""
        }
        Filter {
            id: what
            objectName: "softwareFilter"
            anchors { right: more.left; rightMargin: 4; verticalCenter: line.verticalCenter }
            width: Math.max(120, Math.min(190, view.width * 0.28))
            model: view.shelf.filters
            chosen: view.shelf.filter
            Accessible.name: qsTr("Category")
            onActivated: index => view.shelf.filter = index
        }
        UButton {
            id: more
            objectName: "softwareFilters"
            anchors { right: ends.left; rightMargin: 4; verticalCenter: line.verticalCenter }
            text: view.shelf.narrowed > 0 ? qsTr("Filters (%1)").arg(view.shelf.narrowed) : qsTr("Filters")
            Accessible.checkable: true
            Accessible.checked: view.filtering
            onClicked: view.wide = !view.filtering
        }
        Row {
            id: ends
            anchors { right: parent.right; rightMargin: 6; verticalCenter: line.verticalCenter }
            spacing: 0
            component Way: UIconButton {
                property bool on: false
                Accessible.role: Accessible.RadioButton
                Accessible.checked: on
                Rectangle { visible: parent.on; anchors.bottom: parent.bottom; width: parent.width; height: 2; color: Theme.accent }
            }
            Way { objectName: "asIcons"; text: qsTr("Icon view"); glyph: UIcon.Overview; on: view.shelf.icons; onClicked: view.shelf.icons = true }
            Way { objectName: "asList"; text: qsTr("List view"); glyph: UIcon.Details; on: !view.shelf.icons; onClicked: view.shelf.icons = false }
            Row { id: extra }
        }
        Row {
            id: others
            objectName: "softwareMoreFilters"
            readonly property real each: Math.min(190, (parent.width - 2 * Theme.pad - 3 * spacing - clear.implicitWidth) / 3)
            x: Theme.pad
            y: Theme.header
            spacing: 6
            visible: view.filtering
            Filter { objectName: "softwareState"; width: others.each; model: view.shelf.states; chosen: view.shelf.wanted; Accessible.name: qsTr("State"); onActivated: index => view.shelf.wanted = index }
            Filter { objectName: "softwarePublisher"; width: others.each; model: view.shelf.publishers; chosen: view.shelf.publisher; Accessible.name: qsTr("Publisher"); onActivated: index => view.shelf.publisher = index }
            Filter { objectName: "softwareTag"; width: others.each; model: view.shelf.tags; chosen: view.shelf.tag; Accessible.name: qsTr("Tag"); onActivated: index => view.shelf.tag = index }
            UButton { id: clear; objectName: "softwareClear"; text: qsTr("Show all"); onClicked: { view.wide = false; view.shelf.clearFilters(); } }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: view.shelf.icons ? 1 : 0; color: Theme.line }
    }
    SoftwareTitles { id: titles; anchors.top: header.bottom; width: parent.width; height: visible ? implicitHeight : 0; visible: !view.shelf.icons; shelf: view.shelf }
    UGrid {
        id: grid
        objectName: "software"
        anchors { left: parent.left; right: parent.right; top: titles.bottom; bottom: parent.bottom; leftMargin: view.shelf.icons ? 6 : 0; topMargin: view.shelf.icons ? 6 : 0 }
        rows: view.shelf
        name: view.title
        chosen: view.shelf.current
        columns: view.shelf.icons ? 0 : 1
        cellHeight: view.shelf.icons ? 96 : Theme.slim
        delegate: view.shelf.icons ? tile : row
        onPicked: key => view.shelf.current = key
        onOpened: key => view.opened(key)
        onColumnsChanged: Qt.callLater(show)
    }
    Component {
        id: tile
        UGridTile {
            required property string name
            required picture
            required hue
            required glyph
            required line
            required tone
            required progress
            objectName: "package:" + key
            text: name
            selected: key === view.shelf.current
        }
    }
    Component {
        id: row
        SoftwareRow { objectName: "package:" + key; columns: titles.columns; selected: key === view.shelf.current }
    }
    UText { anchors.centerIn: grid; visible: view.shelf.state === SoftwareShelf.Loading; text: qsTr("Loading"); color: Theme.muted }
    UEmpty {
        objectName: "softwareEmpty"
        anchors.fill: grid
        visible: view.shelf.state === SoftwareShelf.Empty
        title: view.emptyTitle
        text: view.emptyText
        action: view.emptyAction
        onTriggered: view.emptyTriggered()
    }
    UEmpty {
        objectName: "softwareNoMatch"
        anchors.fill: grid
        visible: view.shelf.state === SoftwareShelf.NoMatch
        glyph: UIcon.Search
        title: qsTr("Nothing found")
        action: qsTr("Show all")
        onTriggered: view.shelf.clearFilters()
    }
    UEmpty {
        objectName: "softwareFailed"
        anchors.fill: grid
        visible: view.shelf.state === SoftwareShelf.Failed
        glyph: UIcon.Alert
        title: qsTr("The list could not be read")
        text: view.failedText
        action: qsTr("Try again")
        onTriggered: view.retried()
    }
}
