pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Code

// One open script: the text, who to run it on, and what came of it.
FocusScope {
    id: view
    required property ScriptEditorDesk desk
    required property string title                     // of its tab
    required property EditorActions acts
    property bool menus: false
    readonly property alias pad: script
    readonly property alias search: finder
    function askLine(): void { sheets.askLine(); }
    Component.onCompleted: desk.source.attach(script.script)

    EditorTargets { id: side; anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 372; desk: view.desk }
    T.SplitView {
        anchors { left: parent.left; right: side.left; top: parent.top; bottom: parent.bottom }
        orientation: Qt.Vertical
        handle: Rectangle { implicitHeight: 5; color: T.SplitHandle.hovered || T.SplitHandle.pressed ? Theme.hover : Theme.page; Rectangle { width: parent.width; height: 1; color: Theme.line } }
        FocusScope {
            focus: true
            T.SplitView.fillHeight: true
            T.SplitView.minimumHeight: 200
            EditorBar { id: over; width: parent.width; desk: view.desk; acts: view.acts; menus: view.menus }
            ToneNote { id: origin; objectName: "editorOrigin"; anchors { left: parent.left; right: parent.right; top: over.bottom; margins: visible ? 6 : 0; leftMargin: Theme.pad; rightMargin: Theme.pad } text: view.desk.source.origin; tone: 2 }
            ScriptPad { id: script; focus: true; anchors { left: parent.left; right: parent.right; top: origin.bottom; topMargin: origin.visible ? 6 : 0; bottom: finder.top } }
            FindBar { id: finder; width: parent.width; anchors.bottom: said.top; pad: script }
            UBanner { id: said; objectName: "editorSaid"; width: parent.width; height: visible ? implicitHeight : 0; anchors.bottom: status.top; text: view.desk.said; tone: view.desk.saidTone; onDismissed: view.desk.dismiss() }
            Item {
                id: status
                width: parent.width
                height: 22
                anchors.bottom: parent.bottom
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                UText { objectName: "position"; x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; text: view.desk.source.position; color: Theme.muted; font.pixelSize: Theme.small }
                Row {
                    anchors { right: parent.right; rightMargin: Theme.pad; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    UText { objectName: "scriptSize"; anchors.verticalCenter: parent.verticalCenter; text: view.desk.size; color: Theme.tones[view.desk.sizeTone]; font.pixelSize: Theme.small; wrapMode: Text.NoWrap }
                    UInfo { height: 20; about: qsTr("the size"); words: qsTr("The script may be 48 KiB, and the whole command, with its arguments, checks and named machines, 64 KiB once written as JSON.") }
                }
            }
        }
        EditorBottom { T.SplitView.preferredHeight: 270; T.SplitView.minimumHeight: 120; desk: view.desk }
    }
    EditorSheets { id: sheets; title: view.title; desk: view.desk; pad: script }
}
