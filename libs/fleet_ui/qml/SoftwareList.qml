pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Software
import Updraft.Fleet.Catalog

// The catalogue, what sorts it, what the machines have, or what is put on them; and making a package or a release of something new.
Item {
    id: side
    required property SoftwareDesk desk
    required property bool configured
    required property bool adding
    signal addAsked(bool on)
    signal ideAsked
    function find(): void {
        if (side.desk.view === SoftwareDesk.Assigned) {
            seek.forceActiveFocus(Qt.ShortcutFocusReason);
            seek.selectAll();
        } else {
            (side.desk.view === SoftwareDesk.Installed ? installed : catalogue).find();
        }
    }
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Software")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        UButton {
            objectName: "openIde"
            kind: "quiet"
            anchors {
                right: add.left
                rightMargin: 2
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("Script IDE")
            onClicked: side.ideAsked()
        }
        UButton {
            id: add
            objectName: "addSoftware"
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("Add…")
            Accessible.name: qsTr("Add software")
            enabled: !side.adding
            onClicked: side.addAsked(true)
        }
    }
    readonly property list<string> places: [qsTr("Catalogue"), qsTr("Categories"), qsTr("Installed"), qsTr("Assigned")]
    readonly property bool tabs: choice.implicitWidth + choice.x <= width
    readonly property bool beside: !tabs || choice.implicitWidth + choice.x + fresh.implicitWidth + 8 <= width     // the button fits into the same line
    UChoice {
        id: choice
        objectName: "views"
        anchors.top: header.bottom
        x: Theme.pad - 8
        visible: side.tabs
        name: qsTr("Show")
        options: side.places
        current: side.desk.view
        onPicked: index => side.desk.view = index
    }
    USelect {
        objectName: "viewsNarrow"
        anchors.top: header.bottom
        x: Theme.pad
        width: side.width - x - (fresh.visible ? fresh.width + 8 : 0) - 6
        visible: !side.tabs
        model: side.places
        currentIndex: side.desk.view
        Accessible.name: qsTr("Show")
        onActivated: index => side.desk.view = index
    }
    Item {
        id: views
        anchors.top: header.bottom
        width: parent.width
        height: Theme.control + (seek.visible || fresh.visible && !side.beside ? Theme.control + 8 : 0)
    }
    UButton {
        id: fresh
        readonly property bool sorts: side.desk.view === SoftwareDesk.Categories
        readonly property bool assigns: side.desk.view === SoftwareDesk.Assigned
        objectName: sorts ? "newSorting" : assigns ? "newAssignment" : "offerPackage"
        anchors {
            right: parent.right
            rightMargin: 6
        }
        y: header.height + (side.beside ? 0 : Theme.control + 8)
        visible: side.configured && side.desk.view !== SoftwareDesk.Installed
        kind: "quiet"
        menu: sorts
        text: sorts ? qsTr("New") : assigns ? qsTr("Assign…") : qsTr("Offer…")
        Accessible.name: sorts ? qsTr("New category, collection or smart group") : assigns ? qsTr("Assign software to machines") : qsTr("Offer a package")
        enabled: why === ""
        why: sorts ? "" : assigns ? side.desk.assigned.whyNot : side.desk.catalog.whyNot
        onClicked: sorts ? kinds.popup(fresh, 0, fresh.height + 2) : assigns ? side.desk.assigned.create() : side.desk.catalog.offer()
        UMenu {
            id: kinds
            Kind {
                objectName: "newSoftwareCategory"
                kind: SortingForm.Software
                text: qsTr("Software category…")
            }
            Kind {
                objectName: "newCollection"
                kind: SortingForm.Collection
                text: qsTr("Collection…")
            }
            Kind {
                objectName: "newMachineCategory"
                kind: SortingForm.Machines
                text: qsTr("Machine category…")
            }
            Kind {
                objectName: "newSmartGroup"
                kind: SortingForm.Smart
                text: qsTr("Smart group…")
            }
        }
    }
    component Kind: UMenuItem {
        required property int kind
        why: {
            side.desk.sorting.list.count;
            return kinds.visible ? side.desk.sorting.whyNotNew(kind) : "";
        }
        enabled: why === ""
        onTriggered: side.desk.sorting.create(kind)
    }
    UBanner {
        id: doubt
        property string read
        objectName: "catalogueNotice"
        anchors {
            left: parent.left
            right: parent.right
            top: views.bottom
        }
        visible: text !== "" && text !== read && side.configured && side.desk.view === SoftwareDesk.Catalogue
        text: side.desk.catalog.notice
        tone: 4
        action: side.desk.catalog.whyNot === "" ? qsTr("Approve again…") : ""
        onTriggered: side.desk.catalog.approveAgain()
        onDismissed: read = text
    }
    component Shelf: SoftwareBrowser {
        anchors {
            left: parent.left
            right: parent.right
            top: doubt.visible ? doubt.bottom : views.bottom
            bottom: parent.bottom
        }
    }
    Connections {
        target: side.desk.shelf
        function onCurrentChanged(): void {
            if (side.desk.chosen !== "") {
                side.addAsked(false);
            }
        }
    }
    Connections {
        target: side.desk.catalog.shelf
        function onCurrentChanged(): void {
            if (side.desk.catalog.chosen !== "") {
                side.addAsked(false);
            }
        }
    }
    Shelf {
        id: catalogue
        visible: side.configured && side.desk.view === SoftwareDesk.Catalogue
        shelf: side.desk.catalog.shelf
        name: qsTr("Catalogue")
        listName: "catalogue"
        emptyTitle: side.desk.catalog.emptyTitle
        emptyText: side.desk.catalog.emptyText
        emptyAction: side.desk.catalog.emptyAction
        failedText: side.desk.catalog.problem
        onEmptyTriggered: side.desk.catalog.startEmpty()
        onRetried: side.desk.catalog.retry()
    }
    Shelf {
        id: installed
        visible: side.configured && side.desk.view === SoftwareDesk.Installed
        shelf: side.desk.shelf
        name: qsTr("Installed")
        listName: "products"
        rowNames: "row-"
        emptyTitle: qsTr("No software reported yet")
        emptyText: qsTr("Agents have not reported any products.")
        failedText: side.desk.problem
        onRetried: side.desk.catalog.retry()
    }
    UList {
        objectName: "sorting"
        anchors {
            left: parent.left
            right: parent.right
            top: views.bottom
            bottom: note.visible ? note.top : parent.bottom
        }
        visible: side.configured && side.desk.view === SoftwareDesk.Categories
        name: qsTr("Categories")
        model: side.desk.sorting.list
        chosen: side.adding ? "" : side.desk.sorting.chosen
        onPicked: key => {
            side.desk.sorting.chosen = key;
            side.addAsked(false);
        }
        section.property: "group"
        section.delegate: GroupHeading {
            required property string section
            text: section
        }
        delegate: UListRow {
            required text
            required line
            objectName: "sort-" + key
            selected: key === (ListView.view as UList)?.chosen
        }
    }
    UField {
        id: seek
        objectName: "assignedSearch"
        x: Theme.pad
        y: header.height + Theme.control + 8
        width: parent.width - x - (side.beside ? Theme.pad : fresh.width + 12)
        visible: side.configured && side.desk.view === SoftwareDesk.Assigned
        placeholderText: qsTr("Software, group or machine")
        text: side.desk.assigned.search
        Accessible.name: qsTr("Search what is assigned")
        onTextEdited: side.desk.assigned.search = text
        Keys.onDownPressed: assigned.forceActiveFocus(Qt.TabFocusReason)
        Keys.onEscapePressed: side.desk.assigned.search = ""
    }
    UList {
        id: assigned
        objectName: "assigned"
        anchors {
            left: parent.left
            right: parent.right
            top: views.bottom
            topMargin: 8
            bottom: parent.bottom
        }
        visible: seek.visible
        focus: false
        name: qsTr("Assigned")
        model: side.desk.assigned.list
        chosen: side.adding ? "" : side.desk.assigned.chosen
        onPicked: key => {
            side.desk.assigned.chosen = key;
            side.addAsked(false);
        }
        section.property: "group"
        section.delegate: GroupHeading {
            required property string section
            text: section
        }
        delegate: UListRow {
            required text
            required line
            required tone
            objectName: "assigned-" + key
            selected: key === (ListView.view as UList)?.chosen
        }
    }
    UText {
        id: note
        objectName: "sortingNote"
        x: Theme.pad
        width: parent.width - 2 * x
        anchors.bottom: parent.bottom
        bottomPadding: 8
        visible: text !== "" && side.configured && side.desk.view === SoftwareDesk.Categories && side.desk.sorting.state === SortingDesk.Shown
        text: side.desk.sorting.note
        color: Theme.muted
        font.pixelSize: Theme.small
    }
}
