pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Code

// The script editor: the open scripts as tabs, one of them in front.
T.ApplicationWindow {
    id: win
    required property EditorTabs docs
    required property ConsoleDesk fleet
    readonly property ScriptEditorDesk desk: docs.desk
    property EditorView view: null                     // of the script in front
    title: (desk.source.modified ? qsTr("%1 (edited) – Script editor") : qsTr("%1 – Script editor")).arg(docs.title)
    width: 1240
    height: Math.max(minimumHeight, Math.min(860, Screen.desktopAvailableHeight - 40))
    minimumWidth: 900
    minimumHeight: 560
    color: Theme.page
    font.pixelSize: Theme.body
    onClosing: close => {
        if (!docs.mayClose()) {
            close.accepted = false;
        }
    }
    onActiveChanged: {
        if (active) {
            desk.look();
        }
    }
    Component.onCompleted: front()
    function front(): void {
        view = views.itemAt(docs.current) as EditorView;
        if (view) {
            view.forceActiveFocus();
        }
    }
    Connections {
        target: win.docs
        function onCloseNow(): void {
            win.close();
        }
        function onCurrentChanged(): void {
            win.front();
        }
    }

    UHelpKey {
        where: "console.editor"
    }
    EditorActions {
        id: menuActs
        docs: win.docs
        pad: win.view ? win.view.pad : null
        onFindAsked: replaces => win.view.search.show(replaces)
        onNextAsked: backwards => win.view.search.next(backwards)
        onLineAsked: win.view.askLine()
    }
    DocTabs {
        id: strip
        width: parent.width
        docs: win.docs
    }
    Item {
        id: stack
        anchors {
            left: parent.left
            right: parent.right
            top: strip.bottom
            bottom: parent.bottom
        }
        Repeater {
            id: views
            model: win.docs
            EditorView {
                width: stack.width
                height: stack.height
                visible: desk === win.desk
                acts: menuActs
            }
        }
    }
    RunSheet {
        desk: win.fleet.review
        here: win.fleet.inEditor
    }
    SureSheet {
        desk: win.fleet.sure
        here: win.fleet.inEditor
    }
    ConfirmSheet {
        desk: win.fleet.confirm
        here: win.fleet.inEditor
    }
    ApproveSheet {
        desk: win.fleet.approving
        here: win.fleet.inEditor
    }
    UWaiting {
        objectName: "working"
        z: 2
        width: parent.width
        on: Activity.on
        name: qsTr("Working")
    }
}
