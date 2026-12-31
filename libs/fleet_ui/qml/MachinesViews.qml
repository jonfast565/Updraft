import QtQuick
import Updraft.Style

// The switch of the Machines page, with how much waits for a person behind it: side by side, or a list where there is no room.
Item {
    id: views
    required property ConsoleDesk desk
    readonly property bool tabs: choice.implicitWidth + choice.x <= width
    readonly property list<string> places: [qsTr("Machines"), desk.joining.waiting > 0 ? qsTr("Joining (%1)").arg(desk.joining.waiting) : qsTr("Joining"), desk.machineSettings.waiting > 0 ? qsTr("Settings (%1)").arg(desk.machineSettings.waiting) : qsTr("Settings")]
    height: Theme.control
    // The list gets narrower with the choice, and the keyboard goes to the control that is there then.
    function go(index: int): void {
        views.desk.machinesView = index;
        Qt.callLater(() => {
            if (!views.tabs) {
                narrow.forceActiveFocus(Qt.TabFocusReason);
            }
        });
    }
    UChoice {
        id: choice
        objectName: "machineViews"
        x: Theme.pad - 8
        visible: views.tabs
        name: qsTr("Show")
        part: "machineView"
        options: views.places
        current: views.desk.machinesView
        onPicked: index => views.go(index)
    }
    USelect {
        id: narrow
        objectName: "machineViewsNarrow"
        x: Theme.pad
        width: views.width - 2 * x
        visible: !views.tabs
        model: views.places
        currentIndex: views.desk.machinesView
        Accessible.name: qsTr("Show")
        onActivated: index => {
            views.go(index);
            currentIndex = Qt.binding(() => views.desk.machinesView);
        }
    }
}
