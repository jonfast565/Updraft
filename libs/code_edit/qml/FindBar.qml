import QtQuick
import Updraft.Style

// Find and replace, under a ScriptPad. Escape closes it and gives the text the keyboard back.
FocusScope {
    id: bar
    required property ScriptPad pad
    property bool replaces: false
    property bool matchCase: false
    property string said                 // how it went
    readonly property ScriptDocument script: pad.script
    function show(replace: bool): void {
        const chosen = script.chosen();
        if (chosen !== "" && chosen.length < 200) {
            what.text = chosen;
        }
        replaces = replace;
        said = "";
        visible = true;
        what.forceActiveFocus(Qt.ShortcutFocusReason);
        what.selectAll();
    }
    function hide(): void {
        visible = false;
        pad.area.forceActiveFocus();
    }
    function go(backwards: bool): void {
        said = script.find(what.text, backwards, matchCase, false);
    }
    function next(backwards: bool): void {
        if (what.text === "" || !visible) {
            show(false);
        } else {
            go(backwards);
        }
    }
    visible: false
    implicitHeight: visible ? parts.height + 12 : 0
    Keys.onEscapePressed: hide()
    Rectangle {
        anchors.fill: parent
        color: Theme.panel
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    Flow {
        id: parts
        anchors {
            left: parent.left
            right: shut.left
            top: parent.top
            margins: 6
        }
        spacing: 6
        UField {
            id: what
            objectName: "findWhat"
            focus: true
            width: 180
            placeholderText: qsTr("Find")
            Accessible.name: qsTr("Find")
            onTextEdited: bar.said = bar.script.find(text, false, bar.matchCase, true)
            onAccepted: bar.go(false)
        }
        UButton {
            objectName: "findPrevious"
            text: qsTr("Previous")
            Accessible.name: qsTr("Find previous")
            onClicked: bar.go(true)
        }
        UButton {
            objectName: "findNext"
            text: qsTr("Next")
            Accessible.name: qsTr("Find next")
            onClicked: bar.go(false)
        }
        UCheck {
            objectName: "findCase"
            height: Theme.control
            text: qsTr("Match case")
            on: bar.matchCase
            onClicked: bar.matchCase = !bar.matchCase
        }
        UText {
            objectName: "findSaid"
            height: Theme.control
            visible: text !== ""
            verticalAlignment: Text.AlignVCenter
            text: bar.said
            color: Theme.muted
            wrapMode: Text.NoWrap
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        Row {
            visible: bar.replaces
            spacing: 6
            UField {
                id: other
                objectName: "replaceWith"
                width: 180
                placeholderText: qsTr("Replace with")
                Accessible.name: qsTr("Replace with")
                onAccepted: one.click()
            }
            UButton {
                id: one
                objectName: "replaceOne"
                text: qsTr("Replace")
                onClicked: bar.said = bar.script.replaceOne(what.text, other.text, bar.matchCase)
            }
            UButton {
                objectName: "replaceAll"
                text: qsTr("Replace all")
                onClicked: bar.said = bar.script.replaceAll(what.text, other.text, bar.matchCase)
            }
        }
    }
    UIconButton {
        id: shut
        objectName: "findClose"
        anchors {
            right: parent.right
            rightMargin: 6
        }
        y: 6
        glyph: UIcon.Cancel
        text: qsTr("Close the search")
        onClicked: bar.hide()
    }
}
