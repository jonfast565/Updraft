pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Code

// The script editor: the text, who to run it on, and what came of it.
T.ApplicationWindow {
    id: win
    required property ScriptEditorDesk desk
    required property ConsoleDesk fleet
    property bool menus: Qt.platform.os !== "osx"      // in the window
    title: (desk.source.modified ? qsTr("%1 (edited) – Script editor") : qsTr("%1 – Script editor")).arg(desk.source.title)
    width: 1240
    height: Math.max(minimumHeight, Math.min(860, Screen.desktopAvailableHeight - 40))
    minimumWidth: 900
    minimumHeight: 560
    color: Theme.page
    font.pixelSize: Theme.body
    menuBar: menus ? null : bar.createObject(win) as T.MenuBar
    onClosing: close => { if (!desk.source.mayClose()) close.accepted = false; }
    onActiveChanged: if (active) desk.look()
    Component.onCompleted: { desk.source.attach(script.script); script.area.forceActiveFocus(); }
    Component { id: bar; EditorMenus { acts: menuActs } }
    Connections { target: win.desk.source; function onCloseNow(): void { win.close(); } }

    EditorActions { id: menuActs; desk: win.desk; pad: script; onFindAsked: replaces => finder.show(replaces); onNextAsked: backwards => finder.next(backwards); onLineAsked: sheets.askLine(); onCloseAsked: win.close() }
    EditorTargets { id: side; anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 372; desk: win.desk }
    T.SplitView {
        id: split
        anchors { left: parent.left; right: side.left; top: parent.top; bottom: parent.bottom }
        orientation: Qt.Vertical
        handle: Rectangle { implicitHeight: 5; color: T.SplitHandle.hovered || T.SplitHandle.pressed ? Theme.hover : Theme.page; Rectangle { width: parent.width; height: 1; color: Theme.line } }
        Item {
            T.SplitView.fillHeight: true
            T.SplitView.minimumHeight: 200
            EditorBar { id: over; width: parent.width; desk: win.desk; acts: menuActs; menus: win.menus }
            ToneNote { id: origin; objectName: "editorOrigin"; anchors { left: parent.left; right: parent.right; top: over.bottom; margins: visible ? 6 : 0; leftMargin: Theme.pad; rightMargin: Theme.pad } text: win.desk.source.origin; tone: 2 }
            ScriptPad { id: script; anchors { left: parent.left; right: parent.right; top: origin.bottom; topMargin: origin.visible ? 6 : 0; bottom: finder.top } }
            FindBar { id: finder; width: parent.width; anchors.bottom: said.top; pad: script }
            UBanner { id: said; objectName: "editorSaid"; width: parent.width; height: visible ? implicitHeight : 0; anchors.bottom: status.top; text: win.desk.said; tone: win.desk.saidTone; onDismissed: win.desk.dismiss() }
            Item {
                id: status
                width: parent.width
                height: 22
                anchors.bottom: parent.bottom
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                UText { objectName: "position"; x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: win.desk.source.position; color: Theme.muted; font.pixelSize: Theme.small }
                Row {
                    anchors { right: parent.right; rightMargin: Theme.pad; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    UText { objectName: "scriptSize"; anchors.verticalCenter: parent.verticalCenter; text: win.desk.size; color: Theme.tones[win.desk.sizeTone]; font.pixelSize: Theme.small; wrapMode: Text.NoWrap }
                    UInfo { height: 20; about: qsTr("the size"); words: qsTr("The script may be 48 KiB, and the whole command, with its arguments, checks and named machines, 64 KiB once written as JSON.") }
                }
            }
        }
        EditorBottom { T.SplitView.preferredHeight: 270; T.SplitView.minimumHeight: 120; desk: win.desk }
    }
    EditorSheets { id: sheets; desk: win.desk; pad: script }
    RunSheet { desk: win.fleet.review; here: win.fleet.inEditor }
    SureSheet { desk: win.fleet.sure; here: win.fleet.inEditor }
    SignSheet { desk: win.fleet.signing; here: win.fleet.inEditor }
}
