import QtQuick
import Updraft.Style

// Find and replace in the script above it.
Item {
    id: bar
    required property ScriptPad pad
    property bool replaces: false
    property bool matchCase: false
    function show(replace: bool): void {
        replaces = replace;
        visible = true;
        const chosen = pad.area.selectedText;
        if (chosen !== "" && chosen.length < 200 && !/[\u2028\u2029\n]/.test(chosen)) what.text = chosen;
        what.forceActiveFocus(Qt.ShortcutFocusReason);
        what.selectAll();
    }
    function hide(): void { visible = false; pad.area.forceActiveFocus(); }
    function go(backwards: bool): void { found.text = pad.script.find(what.text, backwards, matchCase, false); }
    function next(backwards: bool): void { if (what.text === "") show(false); else go(backwards); }
    visible: false
    implicitHeight: visible ? rows.height + 10 : 0
    Keys.onEscapePressed: hide()
    Rectangle { width: parent.width; height: 1; color: Theme.line }
    Column {
        id: rows
        x: Theme.pad
        y: 6
        width: parent.width - 2 * x
        spacing: 4
        Row {
            spacing: 6
            UField { id: what; objectName: "findWhat"; width: 220; placeholderText: qsTr("Find"); Accessible.name: qsTr("Find"); onTextEdited: found.text = bar.pad.script.find(text, false, bar.matchCase, true); onAccepted: bar.go(false) }
            UButton { objectName: "findPrevious"; text: qsTr("Previous"); onClicked: bar.go(true) }
            UButton { objectName: "findNext"; text: qsTr("Next"); onClicked: bar.go(false) }
            UCheck { objectName: "findCase"; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Match case"); on: bar.matchCase; onClicked: bar.matchCase = !bar.matchCase }
            UText { id: found; objectName: "findSaid"; anchors.verticalCenter: parent.verticalCenter; color: Theme.muted; wrapMode: Text.NoWrap }
        }
        Row {
            visible: bar.replaces
            spacing: 6
            UField { id: other; objectName: "replaceWith"; width: 220; placeholderText: qsTr("Replace with"); Accessible.name: qsTr("Replace with") }
            UButton { objectName: "replaceOne"; text: qsTr("Replace"); onClicked: found.text = bar.pad.script.replaceOne(what.text, other.text, bar.matchCase) }
            UButton { objectName: "replaceAll"; text: qsTr("Replace all"); onClicked: found.text = bar.pad.script.replaceAll(what.text, other.text, bar.matchCase) }
        }
    }
    UIconButton { objectName: "findClose"; anchors { right: parent.right; rightMargin: 6 } y: 6; glyph: UIcon.Cancel; text: qsTr("Close the search"); onClicked: bar.hide() }
}
