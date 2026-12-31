import QtQuick
import QtQuick.Templates as T
import Updraft.Code

// What the script editor's menus do, and their shortcuts.
Item {
    id: acts
    required property EditorTabs docs
    readonly property ScriptEditorDesk desk: docs.desk
    required property ScriptPad pad
    signal findAsked(bool replaces)
    signal nextAsked(bool backwards)
    signal lineAsked
    readonly property ScriptSource source: desk.source
    property alias fresh: aFresh
    property alias load: aLoad
    property alias save: aSave
    property alias saveAs: aSaveAs
    property alias shut: aShut
    property alias undo: aUndo
    property alias redo: aRedo
    property alias find: aFind
    property alias next: aNext
    property alias previous: aPrevious
    property alias replace: aReplace
    property alias line: aLine
    property alias indent: aIndent
    property alias unindent: aUnindent
    property alias comment: aComment
    property alias complete: aComplete
    property alias larger: aLarger
    property alias smaller: aSmaller
    property alias normal: aNormal
    property alias start: aStart
    property alias again: aAgain
    property alias check: aCheck
    T.Action {
        id: aFresh
        text: qsTr("New")
        shortcut: StandardKey.New
        onTriggered: acts.docs.startNew()
    }
    T.Action {
        id: aLoad
        text: qsTr("Open…")
        shortcut: StandardKey.Open
        onTriggered: acts.docs.open()
    }
    T.Action {
        id: aSave
        text: acts.source.title === qsTr("Untitled") ? qsTr("Save…") : qsTr("Save")
        shortcut: StandardKey.Save
        onTriggered: acts.source.save()
    }
    T.Action {
        id: aSaveAs
        text: qsTr("Save as…")
        shortcut: "Ctrl+Shift+S"
        onTriggered: acts.source.saveAs()
    }
    T.Action {
        id: aShut
        text: qsTr("Close tab")
        shortcut: "Ctrl+W"
        onTriggered: acts.docs.close(acts.docs.current)
    }
    T.Action {
        id: aUndo
        text: qsTr("Undo")
        onTriggered: acts.pad.area.undo()
    }
    T.Action {
        id: aRedo
        text: qsTr("Redo")
        onTriggered: acts.pad.area.redo()
    }
    T.Action {
        id: aFind
        text: qsTr("Find")
        shortcut: StandardKey.Find
        onTriggered: acts.findAsked(false)
    }
    T.Action {
        id: aNext
        text: qsTr("Find next")
        shortcut: StandardKey.FindNext
        onTriggered: acts.nextAsked(false)
    }
    T.Action {
        id: aPrevious
        text: qsTr("Find previous")
        shortcut: StandardKey.FindPrevious
        onTriggered: acts.nextAsked(true)
    }
    T.Action {
        id: aReplace
        text: qsTr("Replace")
        shortcut: "Ctrl+Alt+F"
        onTriggered: acts.findAsked(true)
    }
    T.Action {
        id: aLine
        text: qsTr("Go to line…")
        shortcut: "Ctrl+L"
        onTriggered: acts.lineAsked()
    }
    T.Action {
        id: aIndent
        text: qsTr("Indent")
        shortcut: "Ctrl+]"
        onTriggered: acts.pad.script.key(Qt.Key_Tab, Qt.NoModifier)
    }
    T.Action {
        id: aUnindent
        text: qsTr("Unindent")
        shortcut: "Ctrl+["
        onTriggered: acts.pad.script.key(Qt.Key_Backtab, Qt.NoModifier)
    }
    T.Action {
        id: aComment
        text: qsTr("Comment or uncomment")
        shortcut: "Ctrl+/"
        onTriggered: acts.pad.script.toggleComment()
    }
    T.Action {
        id: aComplete
        text: qsTr("Complete word")
        onTriggered: acts.pad.script.complete()
    }
    T.Action {
        id: aLarger
        text: qsTr("Zoom in")
        shortcut: StandardKey.ZoomIn
        onTriggered: acts.pad.size = Math.min(32, acts.pad.size + 1)
    }
    T.Action {
        id: aSmaller
        text: qsTr("Zoom out")
        shortcut: StandardKey.ZoomOut
        onTriggered: acts.pad.size = Math.max(9, acts.pad.size - 1)
    }
    T.Action {
        id: aNormal
        text: qsTr("Normal size")
        shortcut: "Ctrl+0"
        onTriggered: acts.pad.size = acts.pad.usual
    }
    T.Action {
        id: aStart
        text: qsTr("Run…")
        shortcut: "Ctrl+Return"
        enabled: acts.desk.whyNotRun === ""
        onTriggered: acts.desk.run()
    }
    T.Action {
        id: aAgain
        text: acts.desk.againAsks ? qsTr("Run again…") : qsTr("Run again")
        shortcut: "Ctrl+Shift+Return"
        enabled: acts.desk.whyNotAgain === ""
        onTriggered: acts.desk.runAgain()
    }
    T.Action {
        id: aCheck
        text: qsTr("Check syntax")
        shortcut: "Ctrl+Shift+K"
        onTriggered: acts.desk.checkSyntax()
    }
}
