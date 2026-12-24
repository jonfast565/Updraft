pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Software

// The catalogue, what sorts it, or what the machines have; and making a package or a release of something new.
Item {
    id: side
    required property SoftwareDesk desk
    required property bool configured
    required property bool adding
    signal addAsked(bool on)
    signal ideAsked
    function find(): void { (side.desk.view === SoftwareDesk.Installed ? installed : catalogue).find(); }
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText { x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Software"); font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
        UButton { objectName: "openIde"; kind: "quiet"; anchors { right: add.left; rightMargin: 2; verticalCenter: parent.verticalCenter } text: qsTr("Script IDE"); onClicked: side.ideAsked() }
        UButton { id: add; objectName: "addSoftware"; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } text: qsTr("Add…"); Accessible.name: qsTr("Add software"); enabled: !side.adding; onClicked: side.addAsked(true) }
    }
    UChoice {
        id: views
        objectName: "views"
        anchors.top: header.bottom
        x: Theme.pad - 8
        name: qsTr("Show")
        options: [qsTr("Catalogue"), qsTr("Categories"), qsTr("Installed")]
        current: side.desk.view
        onPicked: index => side.desk.view = index
    }
    UButton {
        id: fresh
        readonly property bool sorts: side.desk.view === SoftwareDesk.Categories
        objectName: sorts ? "newSorting" : "offerPackage"
        anchors { right: parent.right; rightMargin: 6; verticalCenter: views.verticalCenter }
        visible: side.configured && side.desk.view !== SoftwareDesk.Installed
        kind: "quiet"
        menu: sorts
        text: sorts ? qsTr("New") : qsTr("Offer…")
        Accessible.name: sorts ? qsTr("New category, collection or smart group") : qsTr("Offer a package")
        enabled: sorts || side.desk.catalog.whyNot === ""
        why: sorts ? "" : side.desk.catalog.whyNot
        onClicked: sorts ? kinds.popup(fresh, 0, fresh.height + 2) : side.desk.catalog.offer()
        UMenu {
            id: kinds
            component Kind: UMenuItem {
                required property int kind
                why: { side.desk.sorting.list.count; return kinds.visible ? side.desk.sorting.whyNotNew(kind) : ""; }
                enabled: why === ""
                onTriggered: side.desk.sorting.create(kind)
            }
            Kind { objectName: "newSoftwareCategory"; kind: SortingForm.Software; text: qsTr("Software category…") }
            Kind { objectName: "newCollection"; kind: SortingForm.Collection; text: qsTr("Collection…") }
            Kind { objectName: "newMachineCategory"; kind: SortingForm.Machines; text: qsTr("Machine category…") }
            Kind { objectName: "newSmartGroup"; kind: SortingForm.Smart; text: qsTr("Smart group…") }
        }
    }
    UBanner {
        id: doubt
        property string read
        objectName: "catalogueNotice"
        anchors { left: parent.left; right: parent.right; top: views.bottom }
        visible: text !== "" && text !== read && side.configured && side.desk.view === SoftwareDesk.Catalogue
        text: side.desk.catalog.notice
        tone: 4
        action: side.desk.catalog.whyNot === "" ? qsTr("Sign again…") : ""
        onTriggered: side.desk.catalog.resign()
        onDismissed: read = text
    }
    component Shelf: SoftwareBrowser {
        anchors { left: parent.left; right: parent.right; top: doubt.visible ? doubt.bottom : views.bottom; bottom: parent.bottom }
    }
    Connections {
        target: side.desk.shelf
        function onCurrentChanged(): void { if (side.desk.chosen !== "") side.addAsked(false); }
    }
    Connections {
        target: side.desk.catalog.shelf
        function onCurrentChanged(): void { if (side.desk.catalog.chosen !== "") side.addAsked(false); }
    }
    Shelf {
        id: catalogue
        visible: side.configured && side.desk.view === SoftwareDesk.Catalogue
        shelf: side.desk.catalog.shelf
        name: qsTr("Catalogue")
        listName: "catalogue"
        emptyTitle: side.desk.catalog.emptyTitle
        emptyText: side.desk.catalog.emptyText
        emptyAction: side.desk.catalog.whyNot === "" ? qsTr("Offer…") : ""
        failedText: side.desk.catalog.problem
        onEmptyTriggered: side.desk.catalog.offer()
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
        anchors { left: parent.left; right: parent.right; top: views.bottom; bottom: note.visible ? note.top : parent.bottom }
        visible: side.configured && side.desk.view === SoftwareDesk.Categories
        name: qsTr("Categories")
        model: side.desk.sorting.list
        chosen: side.adding ? "" : side.desk.sorting.chosen
        onPicked: key => { side.desk.sorting.chosen = key; side.addAsked(false); }
        section.property: "group"
        section.delegate: GroupHeading { required property string section; text: section }
        delegate: UListRow { required text; required line; objectName: "sort-" + key; selected: key === (ListView.view as UList)?.chosen }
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
