pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The machines, as many columns as fit. Click chooses one, with Shift or Ctrl/⌘ or the boxes several.
Item {
    id: view
    required property MachinesDesk desk
    signal menuAsked(Item from, real x, real y)
    property real switchRoom: 0    // for the switch of the page, under the name
    property bool some: true       // there are machines: without one only the name is there
    function find(): void {
        search.forceActiveFocus(Qt.ShortcutFocusReason);
        search.selectAll();
    }
    // Which columns there is room for: the first ones matter most. Then in the order they are read.
    readonly property var columns: {
        const all = [
            {
                column: MachinesDesk.Name,
                title: qsTr("Name"),
                least: 150,
                order: 0
            },
            {
                column: MachinesDesk.Status,
                title: qsTr("Status"),
                least: 78,
                order: 1
            },
            {
                column: MachinesDesk.Compliance,
                title: qsTr("Compliance"),
                least: 112,
                order: 6
            },
            {
                column: MachinesDesk.LastSeen,
                title: qsTr("Last seen"),
                least: 96,
                order: 5
            },
            {
                column: MachinesDesk.Groups,
                title: qsTr("Groups"),
                least: 100,
                order: 2
            },
            {
                column: MachinesDesk.Tags,
                title: qsTr("Tags"),
                least: 100,
                order: 3
            },
            {
                column: MachinesDesk.Software,
                title: qsTr("Software"),
                least: 170,
                order: 4
            }
        ];
        let room = width - 34 - Theme.pad;
        const shown = [];
        for (const c of all) {
            if (c.least > room) {
                break;
            }
            room -= c.least;
            shown.push(c);
        }
        const spare = [MachinesDesk.Name, MachinesDesk.Software].filter(n => shown.some(c => c.column === n));   // the wide ones share what is left
        return shown.map(c => ({
                    column: c.column,
                    title: c.title,
                    order: c.order,
                    width: c.least + (spare.includes(c.column) ? room / spare.length : 0)
                })).sort((a, b) => a.order - b.order);
    }

    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            id: heading
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Machines")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        UText {
            id: many
            objectName: "many"
            anchors {
                left: heading.right
                leftMargin: 8
                baseline: heading.baseline
            }
            visible: view.width > 480 && view.some
            text: view.desk.list.count === view.desk.total ? view.desk.total : qsTr("%1 of %2").arg(view.desk.list.count).arg(view.desk.total)
            color: Theme.muted
            wrapMode: Text.NoWrap
        }
        UField {
            id: search
            objectName: "search"
            visible: view.some
            anchors {
                left: many.visible ? many.right : heading.right
                leftMargin: 14
                right: tools.left
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            placeholderText: qsTr("Search")
            text: view.desk.search
            Accessible.name: qsTr("Search machines")
            onTextEdited: view.desk.search = text
            Keys.onDownPressed: list.forceActiveFocus(Qt.TabFocusReason)
            Keys.onEscapePressed: view.desk.search = ""
        }
        Row {
            id: tools
            visible: view.some
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            spacing: 2
            UButton {
                id: filter
                objectName: "filters"
                text: qsTr("Filters")
                menu: true
                onClicked: filters.open()
            }
            UIconButton {
                id: export_
                objectName: "export"
                text: qsTr("Export the list…")
                glyph: UIcon.Update
                enabled: view.desk.list.count > 0
                onClicked: view.desk.exportCsv()
            }
        }
        MachineFilters {
            id: filters
            x: tools.x + filter.width - width
            y: header.height - 4
            desk: view.desk
        }
    }
    Flow {
        id: chips
        x: Theme.pad
        anchors.top: header.bottom
        anchors.topMargin: view.switchRoom
        visible: view.some
        width: parent.width - 2 * x
        height: inForce.count > 0 ? implicitHeight + 6 : 0
        spacing: 4
        Repeater {
            id: inForce
            model: view.desk.filters
            UChip {
                required property var modelData
                objectName: "chip-" + modelData.key
                text: modelData.text
                hint: qsTr("Clear this filter")
                onClicked: view.desk.clearFilter(modelData.key)
            }
        }
        UText {
            visible: text !== ""
            height: 22
            verticalAlignment: Text.AlignVCenter
            text: view.desk.found
            font.pixelSize: Theme.small
            color: view.desk.wrong ? Theme.tones[view.desk.stale ? 4 : 5] : Theme.muted
        }
        UButton {
            objectName: "staleRetry"
            visible: view.desk.stale
            height: 22
            kind: "quiet"
            text: qsTr("Try again")
            Accessible.name: qsTr("Ask again which machines it holds for")
            onClicked: view.desk.again()
        }
    }
    Item {
        id: titles
        anchors.top: chips.bottom
        visible: view.some
        width: parent.width
        height: 24
        UTick {
            id: every
            objectName: "all"
            x: 9
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Choose all shown")
            on: view.desk.chosen > 0 && view.desk.chosen === view.desk.list.count
            some: view.desk.chosen > 0
            onClicked: every.on ? view.desk.list.clear() : view.desk.list.chooseAll()
        }
        Row {
            x: 34
            Repeater {
                model: view.columns
                T.AbstractButton {
                    id: head
                    required property var modelData
                    readonly property bool sorts: view.desk.sortColumn === modelData.column
                    objectName: "sort" + modelData.column
                    width: modelData.width
                    height: 24
                    text: modelData.title
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: sorts ? (view.desk.descending ? qsTr("%1, sorted downwards") : qsTr("%1, sorted upwards")).arg(text) : qsTr("Sort by %1").arg(text)
                    onClicked: view.desk.sortBy(modelData.column)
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
                    contentItem: Item {
                        UText {
                            id: said
                            anchors.verticalCenter: parent.verticalCenter
                            text: head.text
                            font.pixelSize: Theme.small
                            font.weight: Font.DemiBold
                            color: head.sorts || head.hovered ? Theme.ink : Theme.muted
                            wrapMode: Text.NoWrap
                        }
                        UIcon {
                            visible: head.sorts
                            anchors {
                                left: said.right
                                leftMargin: 3
                                verticalCenter: parent.verticalCenter
                            }
                            width: 12
                            height: 12
                            name: UIcon.Down
                            color: Theme.ink
                            rotation: view.desk.descending ? 0 : 180
                        }
                    }
                    background: Item {
                        UFocus {
                            anchors.margins: 0
                            shown: head.visualFocus
                        }
                    }
                }
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    ListView {
        id: list
        objectName: "machines"
        visible: view.some
        property bool keyed: false
        anchors {
            left: parent.left
            right: parent.right
            top: titles.bottom
            bottom: parent.bottom
        }
        clip: true
        activeFocusOnTab: true
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        reuseItems: true
        model: view.desk.list
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Machines")
        T.ScrollBar.vertical: UScroll {}
        onActiveFocusChanged: {
            if (activeFocus) {
                keyed = true;   // a click takes it back
            }
        }
        function go(by: int, event: var): void {
            keyed = true;
            view.desk.list.step(by, (event.modifiers & Qt.ShiftModifier) !== 0);
            positionViewAtIndex(view.desk.list.rowOf(view.desk.list.cursor), ListView.Contain);
        }
        Keys.onPressed: event => {
            const page = Math.max(1, Math.floor(height / Theme.slim) - 1);
            const by = ({
                    [Qt.Key_Up]: -1,
                    [Qt.Key_Down]: 1,
                    [Qt.Key_PageUp]: -page,
                    [Qt.Key_PageDown]: page,
                    [Qt.Key_Home]: -count,
                    [Qt.Key_End]: count
                })[event.key];
            if (by !== undefined) {
                go(by, event);
            } else if (event.matches(StandardKey.SelectAll)) {
                view.desk.list.chooseAll();
            } else if (event.key === Qt.Key_Escape && view.desk.chosen > 0) {
                view.desk.list.clear();
            } else if (event.key === Qt.Key_Space && view.desk.list.cursor !== "") {
                view.desk.list.toggle(view.desk.list.cursor);
            } else {
                return;
            }
            event.accepted = true;
        }
        property MachineRow told: null   // under the pointer, with something to say
        UTip {
            parent: list.told ?? list
            x: list.told?.tipAt ?? 0
            shown: list.told !== null
            text: list.told?.tip ?? ""
        }
        delegate: MachineRow {
            onTipChanged: {
                if (tip !== "") {
                    list.told = this;
                } else if (list.told === this) {
                    list.told = null;
                }
            }
            width: list.width
            columns: view.columns
            ring: list.keyed && list.activeFocus && key === view.desk.list.cursor
            onPicked: how => {
                list.forceActiveFocus(Qt.MouseFocusReason);
                list.keyed = false;
                if (how === MachineRow.Extend) {
                    view.desk.list.extendTo(key);
                } else if (how === MachineRow.Toggle) {
                    view.desk.list.toggle(key);
                } else {
                    view.desk.list.choose(key);
                }
            }
            onMenuAsked: (x, y) => {
                if (!chosen) {
                    view.desk.list.choose(key);
                }
                view.menuAsked(this, x, y);
            }
        }
    }
    UEmpty {
        objectName: "noMatch"
        anchors {
            fill: list
        }
        visible: view.desk.state === MachinesDesk.NoMatch || view.desk.state === MachinesDesk.Searching
        glyph: UIcon.Search
        title: view.desk.state === MachinesDesk.Searching ? qsTr("Searching") : qsTr("No machine fits")
        action: view.desk.state === MachinesDesk.Searching ? "" : qsTr("Clear filters")
        onTriggered: view.desk.clearFilters()
    }
}
