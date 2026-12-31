pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The packager: drop a file, look over what was filled in, make it. A window of its own, or a page of the console.
FocusScope {
    id: pane
    required property PackagerDesk desk
    readonly property bool filled: desk.stage === PackagerDesk.Filling || desk.stage === PackagerDesk.Making
    readonly property int stage: desk.stage
    onVisibleChanged: {
        if (visible) {
            desk.refresh();
        }
    }
    onStageChanged: {
        if (stage === PackagerDesk.Waiting) {
            choose.begin();
        }
    }

    PackagerMessage {
        id: message
        objectName: "message"
        width: parent.width
        desk: pane.desk
    }
    Item {
        id: body
        anchors {
            top: message.visible ? message.bottom : parent.top
            bottom: foot.visible ? foot.top : parent.bottom
            left: parent.left
            right: parent.right
        }
        ChoosePane {
            id: choose
            anchors.fill: parent
            visible: !pane.filled
            focus: !pane.filled
            desk: pane.desk
            inviting: drops.containsDrag
        }
        Flickable {
            id: flick
            anchors.fill: parent
            visible: pane.filled
            contentHeight: form.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: UScroll {}
            // the field that has the keyboard is in sight
            function reveal(): void {
                const it = pane.Window.activeFocusItem;
                if (!visible || !it || !form.holds(it)) {
                    return;
                }
                const top = it.mapToItem(form, 0, 0).y;
                if (top < contentY + 24) {
                    contentY = Math.max(0, top - 24);
                } else if (top + it.height > contentY + height - 12) {
                    contentY = Math.min(Math.max(0, contentHeight - height), top + it.height + 12 - height);
                }
            }
            Connections {
                target: pane.Window.window
                function onActiveFocusItemChanged(): void {
                    flick.reveal();
                }
            }
            onContentHeightChanged: Qt.callLater(reveal)   // a field above it came or went
            onHeightChanged: Qt.callLater(reveal)
            PackagerForm {
                id: form
                width: flick.width
                enabled: pane.desk.stage === PackagerDesk.Filling
                desk: pane.desk
            }
        }
    }
    MakeBar {
        id: foot
        visible: pane.filled
        anchors.bottom: parent.bottom
        width: parent.width
        desk: pane.desk
    }
    DropArea {
        id: drops
        anchors.fill: parent
        enabled: !pane.desk.busy
        onEntered: drag => {
            drag.accepted = pane.desk.takes(drag.urls);
        }
        onDropped: drop => {
            drop.accept(Qt.CopyAction);
            pane.desk.drop(drop.urls);
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: drops.containsDrag
        color: "transparent"
        border.width: 2
        border.color: Theme.accent
    }
    Connections {
        target: pane.desk
        function onLooked(): void {
            if (!pane.filled) {
                return choose.begin();
            }
            flick.contentY = 0;
            form.begin();
        }
        function onAsked(): void {
            question.open();
        }
    }
    USheet {
        id: question
        objectName: "question"
        property bool yes: false
        title: pane.desk.question
        words: pane.desk.questionWords
        verb: pane.desk.questionVerb
        danger: true
        onAboutToShow: yes = false
        onAccepted: yes = true
        onClosed: pane.desk.answer(yes)
    }
}
