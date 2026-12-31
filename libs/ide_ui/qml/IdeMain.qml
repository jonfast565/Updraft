pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Code

// The IDE: the open installer scripts as tabs, one of them in front.
T.ApplicationWindow {
    id: win
    required property IdeTabs docs
    readonly property IdeDesk desk: docs.desk
    property IdeView view: null                        // of the script in front
    readonly property bool writing: desk.place === IdeDesk.Script
    property bool menus: Qt.platform.os !== "osx"      // in the window
    signal quitAsked
    title: (desk.modified ? qsTr("%1 (edited) – Updraft IDE") : qsTr("%1 – Updraft IDE")).arg(docs.title)
    width: 1080
    height: 720
    minimumWidth: 720
    minimumHeight: 460
    color: Theme.page
    font.pixelSize: Theme.body
    onClosing: close => close.accepted = docs.mayClose()
    menuBar: menus ? null : bar.createObject(win) as T.MenuBar

    Component.onCompleted: front()
    function front(): void {
        view = views.itemAt(docs.current) as IdeView;
        if (view) {
            view.forceActiveFocus();
        }
    }

    Component {
        id: bar
        IdeMenus {
            docs: win.docs
            onFindAsked: replace => win.view.find(replace)
            onLineAsked: win.view.askLine()
            onCommentAsked: win.view.comment()
            onCompleteAsked: win.view.complete()
            onColorsAsked: look.open()
            onNextAsked: forward => win.view.next(forward)
            onZoomAsked: by => win.view.zoom(by)
            onQuitAsked: win.quitAsked()
        }
    }
    UHelpKey {
        where: "ide"
    }
    Shortcut {
        sequences: [StandardKey.New]
        onActivated: win.docs.startNew()
    }
    Shortcut {
        sequences: [StandardKey.Open]
        onActivated: win.docs.chooseFile()
    }
    Shortcut {
        sequences: [StandardKey.Save]
        onActivated: win.desk.save()
    }
    Shortcut {
        sequences: [StandardKey.SaveAs]
        onActivated: win.desk.saveAs()
    }
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.docs.close(win.docs.current)
    }
    Shortcut {
        sequences: [StandardKey.Quit]
        enabled: win.menus
        onActivated: win.quitAsked()
    }
    Shortcut {
        sequences: [StandardKey.Undo]
        onActivated: win.desk.undo()
    }
    Shortcut {
        sequences: [StandardKey.Redo]
        onActivated: win.desk.redo()
    }
    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: win.view.find(false)
    }
    Shortcut {
        sequences: [StandardKey.FindNext]
        onActivated: win.view.next(true)
    }
    Shortcut {
        sequences: [StandardKey.FindPrevious]
        onActivated: win.view.next(false)
    }
    Shortcut {
        sequence: "Ctrl+Alt+F"
        onActivated: win.view.find(true)
    }
    Shortcut {
        sequence: "Ctrl+L"
        onActivated: win.view.askLine()
    }
    Shortcut {
        sequence: "Ctrl+/"
        enabled: win.writing
        onActivated: win.view.comment()
    }
    Shortcut {
        sequence: "Ctrl+R"
        onActivated: win.desk.preview()
    }
    Shortcut {
        sequence: "Ctrl+B"
        onActivated: win.desk.askBuild()
    }
    Shortcut {
        sequence: "Ctrl+1"
        onActivated: win.desk.showScript()
    }
    Shortcut {
        sequences: [StandardKey.ZoomIn]
        onActivated: win.view.zoom(1)
    }
    Shortcut {
        sequences: [StandardKey.ZoomOut]
        onActivated: win.view.zoom(-1)
    }
    Shortcut {
        sequence: "Ctrl+0"
        onActivated: win.view.zoom(0)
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
            IdeView {
                width: stack.width
                height: stack.height
                visible: desk === win.desk
                docs: win.docs
                onColorsAsked: look.open()
            }
        }
    }
    UColors {
        id: look
    }
}
