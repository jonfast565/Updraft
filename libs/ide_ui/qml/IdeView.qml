pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Code

// One installer script: its text or one of its forms, and what is wrong with it.
FocusScope {
    id: view
    required property IdeDesk desk
    required property IdeTabs docs
    readonly property bool writing: desk.place === IdeDesk.Script
    signal colorsAsked

    function find(replace: bool): void {
        desk.showScript();
        search.show(replace);
    }
    function next(forward: bool): void {
        desk.showScript();
        search.next(!forward);
    }
    function askLine(): void {
        jump.open();
    }
    function complete(): void {
        desk.showScript();
        editor.script.complete();
    }
    function comment(): void {
        desk.showScript();
        editor.script.toggleComment();
    }
    function zoom(by: int): void {
        editor.size = by === 0 ? editor.usual : Math.max(9, Math.min(32, editor.size + by));
    }

    Workspace {
        id: space
        anchors.fill: parent
        listShown: false
        sidebar: IdeSidebar {
            anchors.fill: parent
            desk: view.desk
            narrow: space.narrow
        }
        detail: Item {
            anchors.fill: parent
            IdeHeader {
                id: head
                width: parent.width
                docs: view.docs
                desk: view.desk
                onFindAsked: replace => view.find(replace)
                onLineAsked: jump.open()
                onCommentAsked: view.comment()
                onCompleteAsked: view.complete()
                onColorsAsked: view.colorsAsked()
            }
            IdeMessage {
                id: strip
                objectName: "message"
                anchors.top: head.bottom
                width: parent.width
                desk: view.desk
            }
            Item {
                id: middle
                anchors {
                    top: strip.visible ? strip.bottom : head.bottom
                    bottom: foot.top
                    left: parent.left
                    right: parent.right
                }
                ScriptPad {
                    id: editor
                    objectName: "pad"
                    visible: view.writing
                    focus: true
                    anchors {
                        top: parent.top
                        left: parent.left
                        right: parent.right
                        bottom: search.top
                    }
                    Component.onCompleted: view.desk.attach(script)
                }
                FindBar {
                    id: search
                    anchors.bottom: parent.bottom
                    width: parent.width
                    pad: editor
                }
                PagesPane {
                    id: pages
                    anchors.fill: parent
                    visible: view.desk.place === IdeDesk.Pages
                    desk: view.desk
                }
                NeedsPane {
                    id: needs
                    anchors.fill: parent
                    visible: view.desk.place === IdeDesk.Needs
                    form: view.desk.needs
                }
            }
            IdeProblems {
                id: foot
                anchors.bottom: parent.bottom
                width: parent.width
                most: Math.round(view.height * 0.24)
                desk: view.desk
            }
        }
    }
    Connections {
        target: view.desk
        function onScriptWanted(): void {
            editor.area.forceActiveFocus();
        }
        function onPlaceChanged(): void {
            if (view.writing) {
                return;
            }
            search.visible = false;
            if (view.desk.place === IdeDesk.Pages) {
                pages.begin();
            } else {
                needs.begin();
            }
        }
        function onUnsavedAsked(): void {
            unsaved.open();
        }
        function onBuildAsked(): void {
            build.open();
        }
        function onReplaceAsked(file: string): void {
            replace.file = file;
            replace.open();
        }
    }
    BuildSheet {
        id: build
        form: view.desk.form
        onAccepted: view.desk.build()
    }
    USheet {
        id: replace
        objectName: "replace"
        property string file
        title: qsTr("Replace the file?")
        words: qsTr("%1 is in that folder already.").arg(file)
        verb: qsTr("Replace")
        danger: true
        onAccepted: view.desk.build(true)
        onRejected: build.open()
    }
    USheet {
        id: unsaved
        objectName: "unsaved"
        property int answer: IdeDesk.Cancel
        title: qsTr("Save the changes?")
        words: qsTr("%1 was edited.").arg(view.docs.title)
        verb: view.desk.path === "" ? qsTr("Save…") : qsTr("Save")
        link: qsTr("Discard changes")
        onAboutToShow: answer = IdeDesk.Cancel
        onAccepted: answer = IdeDesk.Save
        onLinked: {
            answer = IdeDesk.Discard;
            close();
        }
        onClosed: view.desk.answerUnsaved(answer)
    }
    USheet {
        id: jump
        objectName: "jump"
        title: qsTr("Go to line")
        verb: qsTr("Go")
        ready: number.text.trim() !== "" && field.problem === ""
        first: number
        onAboutToShow: number.text = ""
        onAccepted: view.desk.goToLine(parseInt(number.text))
        FormField {
            id: field
            width: parent.width
            problem: view.desk.lineProblem(number.text)
            UField {
                id: number
                objectName: "line"
                width: 120
                wrong: field.problem !== ""
                Accessible.name: qsTr("Line")
                Accessible.description: field.problem
                Keys.onReturnPressed: {
                    if (jump.ready) {
                        jump.accept();
                    }
                }
                Keys.onEnterPressed: {
                    if (jump.ready) {
                        jump.accept();
                    }
                }
            }
        }
    }
}
