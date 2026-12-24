import QtQuick
import Updraft.Style

// Find and replace, under a ScriptPad. Escape closes it and gives the text the keyboard back.
FocusScope {
    id: bar
    required property ScriptPad pad
    property bool replaces: false
    property string said                 // how it went
    readonly property ScriptDocument script: pad.script
    function open(replace: bool): void {
        if (script.chosen() !== "") what.text = script.chosen();
        replaces = replace;
        said = "";
        visible = true;
        what.forceActiveFocus();
        what.selectAll();
    }
    function next(): void { said = script.find(what.text, false, exact.on, false); }
    function previous(): void { said = script.find(what.text, true, exact.on, false); }
    function close(): void {
        visible = false;
        pad.area.forceActiveFocus();
    }
    visible: false
    height: parts.height + 12
    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Theme.panel; Rectangle { width: parent.width; height: 1; color: Theme.line } }
    Flow {
        id: parts
        anchors { left: parent.left; right: shut.left; top: parent.top; margins: 6 }
        spacing: 6
        UField { id: what; objectName: "findText"; focus: true; width: 180; placeholderText: qsTr("Find"); Accessible.name: qsTr("Find"); onTextEdited: bar.said = bar.script.find(text, false, exact.on, true); Keys.onReturnPressed: bar.next(); Keys.onEnterPressed: bar.next() }
        UButton { objectName: "findPrevious"; text: qsTr("Previous"); Accessible.name: qsTr("Find previous"); enabled: what.text !== ""; onClicked: bar.previous() }
        UButton { objectName: "findNext"; text: qsTr("Next"); Accessible.name: qsTr("Find next"); enabled: what.text !== ""; onClicked: bar.next() }
        UCheck { id: exact; objectName: "findCase"; text: qsTr("Match case"); onClicked: on = !on }
        UText { objectName: "findSaid"; height: Theme.control; visible: text !== ""; verticalAlignment: Text.AlignVCenter; text: bar.said; color: Theme.muted; Accessible.role: Accessible.StaticText; Accessible.name: text }
        Row {
            visible: bar.replaces
            spacing: 6
            UField { id: other; objectName: "replaceText"; width: 180; placeholderText: qsTr("Replace with"); Accessible.name: qsTr("Replace with"); Keys.onReturnPressed: one.click(); Keys.onEnterPressed: one.click() }
            UButton { id: one; objectName: "replaceOne"; text: qsTr("Replace"); enabled: what.text !== ""; onClicked: bar.said = bar.script.replaceOne(what.text, other.text, exact.on) }
            UButton { objectName: "replaceAll"; text: qsTr("Replace all"); enabled: what.text !== ""; onClicked: bar.said = bar.script.replaceAll(what.text, other.text, exact.on) }
        }
    }
    UIconButton { id: shut; anchors { right: parent.right; rightMargin: 6 } y: 6; glyph: UIcon.Cancel; text: qsTr("Close find and replace"); onClicked: bar.close() }
}
