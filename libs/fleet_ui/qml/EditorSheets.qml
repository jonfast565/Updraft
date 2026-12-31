import QtQuick
import Updraft.Style
import Updraft.Code

// The script editor's own questions: what happens to unsaved text, and which line to go to.
Item {
    id: sheets
    required property ScriptEditorDesk desk
    required property ScriptPad pad
    required property string title                     // of its tab
    readonly property ScriptSource source: desk.source
    function askLine(): void {
        line.text = String(pad.script.line);
        going.open();
    }
    USheet {
        id: unsaved
        objectName: "unsavedSheet"
        title: qsTr("Save the changes?")
        words: qsTr("%1 has changes that are not saved.").arg(sheets.title)
        verb: sheets.source.title === qsTr("Untitled") ? qsTr("Save…") : qsTr("Save")
        link: qsTr("Don't save")
        onAccepted: sheets.source.answer(ScriptSource.Save)
        onRejected: sheets.source.answer(ScriptSource.Cancel)
        onLinked: {
            close();
            sheets.source.answer(ScriptSource.Discard);
        }
        Connections {
            target: sheets.source
            function onUnsavedAsked(): void {
                unsaved.open();
            }
        }
    }
    USheet {
        id: going
        readonly property int wanted: Number(line.text)
        objectName: "lineSheet"
        title: qsTr("Go to line")
        verb: qsTr("Go")
        width: 300
        first: line
        ready: wanted >= 1 && wanted <= sheets.pad.script.lines && wanted === Math.floor(wanted)
        why: qsTr("1 to %1").arg(sheets.pad.script.lines)
        onAccepted: {
            close();
            sheets.pad.script.goToLine(wanted);
        }
        UField {
            id: line
            objectName: "lineNumber"
            width: 120
            Accessible.name: qsTr("Line")
            onAccepted: {
                if (going.ready) {
                    going.accept();
                }
            }
        }
    }
}
