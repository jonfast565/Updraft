pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Which push to see the results of: those that were for every machine chosen.
USheet {
    id: sheet
    required property ConsoleDesk desk
    property string picked
    property var pushes: []
    objectName: "sharedSheet"
    title: qsTr("Results")
    words: pushes.length > 0 ? qsTr("Commands that were for every machine chosen.") : qsTr("No command was for every machine chosen.")
    width: 460
    verb: qsTr("Show")
    ready: picked !== ""
    why: qsTr("Choose a command.")
    onSubmitted: desk.showShared(picked)
    function ask(): void {
        pushes = desk.sharedResults();
        picked = pushes.length > 0 ? pushes[0].command : "";
        open();
    }
    UList {
        width: parent.width
        height: Math.min(300, count * Theme.slim)
        bottomMargin: 0
        visible: count > 0
        name: qsTr("Commands")
        model: sheet.pushes
        chosen: sheet.picked
        onPicked: key => sheet.picked = key
        delegate: UListRow {
            required property var modelData
            key: modelData.command
            text: modelData.title
            selected: key === sheet.picked
        }
    }
}
