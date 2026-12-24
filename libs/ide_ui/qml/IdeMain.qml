pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Code

// An installer script: its text or one of its forms, and what is wrong with it.
T.ApplicationWindow {
    id: win
    required property IdeDesk desk
    readonly property bool writing: desk.place === IdeDesk.Script
    signal quitAsked
    title: desk.title
    width: 1080
    height: 720
    minimumWidth: 720
    minimumHeight: 460
    color: Theme.page
    font.pixelSize: Theme.body
    onClosing: close => close.accepted = desk.mayClose()
    menuBar: Qt.platform.os === "osx" ? bar.createObject(win) as T.MenuBar : null

    function find(replace: bool): void { desk.showScript(); search.open(replace); }
    function next(forward: bool): void {
        if (!search.visible) return find(false);
        if (forward) search.next(); else search.previous();
    }
    function complete(): void { desk.showScript(); editor.script.complete(); }
    function comment(): void { desk.showScript(); editor.script.toggleComment(); }
    function zoom(by: int): void { editor.size = by === 0 ? editor.usual : Math.max(9, Math.min(32, editor.size + by)); }

    Component {
        id: bar
        IdeMenus { desk: win.desk; onFindAsked: replace => win.find(replace); onLineAsked: jump.open(); onCommentAsked: win.comment(); onCompleteAsked: win.complete(); onColorsAsked: look.open(); onNextAsked: forward => win.next(forward); onZoomAsked: by => win.zoom(by); onCloseAsked: win.close(); onQuitAsked: win.quitAsked() }
    }
    Shortcut { sequences: [StandardKey.New]; onActivated: win.desk.newScript() }
    Shortcut { sequences: [StandardKey.Open]; onActivated: win.desk.chooseFile() }
    Shortcut { sequences: [StandardKey.Save]; onActivated: win.desk.save() }
    Shortcut { sequences: [StandardKey.SaveAs]; onActivated: win.desk.saveAs() }
    Shortcut { sequences: [StandardKey.Close]; onActivated: win.close() }
    Shortcut { sequences: [StandardKey.Quit]; enabled: Qt.platform.os !== "osx"; onActivated: win.quitAsked() }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: win.desk.undo() }
    Shortcut { sequences: [StandardKey.Redo]; onActivated: win.desk.redo() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: win.find(false) }
    Shortcut { sequences: [StandardKey.FindNext]; onActivated: win.next(true) }
    Shortcut { sequences: [StandardKey.FindPrevious]; onActivated: win.next(false) }
    Shortcut { sequence: "Ctrl+Alt+F"; onActivated: win.find(true) }
    Shortcut { sequence: "Ctrl+L"; onActivated: jump.open() }
    Shortcut { sequence: "Ctrl+/"; enabled: win.writing; onActivated: win.comment() }
    Shortcut { sequence: "Ctrl+R"; onActivated: win.desk.preview() }
    Shortcut { sequence: "Ctrl+B"; onActivated: win.desk.askBuild() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.desk.showScript() }
    Shortcut { sequences: [StandardKey.ZoomIn]; onActivated: win.zoom(1) }
    Shortcut { sequences: [StandardKey.ZoomOut]; onActivated: win.zoom(-1) }
    Shortcut { sequence: "Ctrl+0"; onActivated: win.zoom(0) }

    Workspace {
        id: space
        anchors.fill: parent
        listShown: false
        sidebar: IdeSidebar { anchors.fill: parent; desk: win.desk; narrow: space.narrow }
        detail: Item {
            anchors.fill: parent
            IdeHeader { id: head; width: parent.width; desk: win.desk; onFindAsked: replace => win.find(replace); onLineAsked: jump.open(); onCommentAsked: win.comment(); onCompleteAsked: win.complete(); onColorsAsked: look.open() }
            IdeMessage { id: strip; objectName: "message"; anchors.top: head.bottom; width: parent.width; desk: win.desk }
            Item {
                id: middle
                anchors { top: strip.visible ? strip.bottom : head.bottom; bottom: foot.top; left: parent.left; right: parent.right }
                ScriptPad {
                    id: editor
                    objectName: "pad"
                    visible: win.writing
                    focus: true
                    anchors { top: parent.top; left: parent.left; right: parent.right; bottom: search.visible ? search.top : parent.bottom }
                    Component.onCompleted: win.desk.attach(script)
                }
                PadFind { id: search; anchors.bottom: parent.bottom; width: parent.width; pad: editor }
                PagesPane { id: pages; anchors.fill: parent; visible: win.desk.place === IdeDesk.Pages; desk: win.desk }
                NeedsPane { id: needs; anchors.fill: parent; visible: win.desk.place === IdeDesk.Needs; form: win.desk.needs }
            }
            IdeProblems { id: foot; anchors.bottom: parent.bottom; width: parent.width; most: Math.round(win.height * 0.24); desk: win.desk }
        }
    }
    Connections {
        target: win.desk
        function onScriptWanted(): void { editor.area.forceActiveFocus(); }
        function onPlaceChanged(): void {
            if (win.writing) return;
            search.visible = false;
            if (win.desk.place === IdeDesk.Pages) pages.begin(); else needs.begin();
        }
        function onCloseWanted(): void { win.close(); }
        function onUnsavedAsked(): void { unsaved.open(); }
        function onBuildAsked(): void { build.open(); }
        function onReplaceAsked(file: string): void { replace.file = file; replace.open(); }
    }
    UColors { id: look }
    BuildSheet { id: build; form: win.desk.form; onAccepted: win.desk.build() }
    USheet {
        id: replace
        objectName: "replace"
        property string file
        title: qsTr("Replace the file?")
        words: qsTr("%1 is in that folder already.").arg(file)
        verb: qsTr("Replace")
        danger: true
        onAccepted: win.desk.build(true)
        onRejected: build.open()
    }
    USheet {
        id: unsaved
        objectName: "unsaved"
        property int answer: IdeDesk.Cancel
        title: qsTr("Save the changes?")
        words: qsTr("%1 was edited.").arg(win.desk.name)
        verb: win.desk.path === "" ? qsTr("Save…") : qsTr("Save")
        link: qsTr("Discard changes")
        onAboutToShow: answer = IdeDesk.Cancel
        onAccepted: answer = IdeDesk.Save
        onLinked: { answer = IdeDesk.Discard; close(); }
        onClosed: win.desk.answerUnsaved(answer)
    }
    USheet {
        id: jump
        objectName: "jump"
        title: qsTr("Go to line")
        verb: qsTr("Go")
        ready: number.text.trim() !== "" && field.problem === ""
        first: number
        onAboutToShow: number.text = ""
        onAccepted: win.desk.goToLine(parseInt(number.text))
        FormField {
            id: field
            width: parent.width
            problem: win.desk.lineProblem(number.text)
            UField { id: number; objectName: "line"; width: 120; wrong: field.problem !== ""; Accessible.name: qsTr("Line"); Accessible.description: field.problem; Keys.onReturnPressed: if (jump.ready) jump.accept(); Keys.onEnterPressed: if (jump.ready) jump.accept() }
        }
    }
}
