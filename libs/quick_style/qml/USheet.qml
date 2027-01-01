import QtQuick
import QtQuick.Templates as T

// Asks one thing over the window. `verb` names what the button does; Cancel has the keyboard when it cannot be undone.
T.Dialog {
    id: sheet
    property string verb
    property string words            // what is asked, or what it leads to: no explanation
    property string info             // the explanation, behind a button at the title
    property string about: title
    property string article
    property bool danger: false
    property bool ready: true
    property bool stays: false       // the button only says `submitted`: an answer has to come first
    property bool backs: false       // instead of Cancel: one step back
    property string leave: qsTr("Cancel")
    property bool bare: false        // its answers are among the fields
    property string link             // another way, at the left
    property bool busy: Activity.on  // something runs: the line at its top moves
    property string why              // why the button is off, beside it
    property Item first              // what gets the keyboard
    signal submitted
    signal back
    signal linked
    default property alias fields: slot.data
    // In the middle when it opens. What is chosen in it may make it taller or lower: its top stays, and so does what the pointer is on.
    property real top: 0
    readonly property real over: T.Overlay.overlay?.height ?? 0
    x: Math.round(((T.Overlay.overlay?.width ?? width) - width) / 2)
    y: Math.round(Math.max(0, Math.min(top, over - height - 20)))
    parent: T.Overlay.overlay
    function settle(): void {
        top = Math.max(20, (over - height) / 2);
    }
    onAboutToShow: settle()
    onOpened: settle()
    onOverChanged: settle()
    onHeightChanged: {
        if (!opened) {
            settle();
        }
    }
    popupType: T.Popup.Item
    modal: true
    dim: true
    focus: true
    padding: 16
    width: Math.min(420, (T.Overlay.overlay?.width ?? 460) - 40)
    implicitHeight: body.implicitHeight + 2 * padding
    closePolicy: T.Popup.CloseOnEscape
    // As soon as it is there, not when it has faded in: what is typed meanwhile would be lost.
    onVisibleChanged: {
        if (visible) {
            Qt.callLater(begin);
        }
    }
    function begin(): void {
        if (visible) {
            (first && !danger ? first : danger || slot.children.length === 0 ? (danger ? no : yes) : slot.children[0]).forceActiveFocus(Qt.TabFocusReason);
        }
    }
    T.Overlay.modal: Rectangle {
        color: Theme.dark ? "#99060b16" : "#6614233b"
    }
    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: Theme.quick
        }
    }
    background: Rectangle {
        color: Theme.raised
        border.width: 1
        border.color: Theme.edge
    }
    contentItem: Column {
        id: body
        spacing: 8
        Item {   // on the edge, so that nothing moves when it shows
            width: parent.width
            height: 0
            UWaiting {
                objectName: "sheetWorking"
                x: 1 - sheet.padding
                y: 1 - sheet.padding
                width: sheet.width - 2
                on: sheet.busy && sheet.visible
                name: qsTr("Working")
            }
        }
        Row {
            width: parent.width
            spacing: 4
            UText {
                width: Math.min(implicitWidth, parent.width - (more.active ? more.width + 4 : 0))
                text: sheet.title
                font.pixelSize: Theme.title
                font.weight: Font.Bold
            }
            UInfoSlot {
                id: more
                anchors.verticalCenter: parent.verticalCenter
                about: sheet.about
                words: sheet.info
                article: sheet.article
            }
        }
        UText {
            width: parent.width
            visible: text !== ""
            text: sheet.words
            color: Theme.muted
        }
        Column {
            id: slot
            width: parent.width
            spacing: 8
        }
        Item {
            visible: !sheet.bare
            width: 1
            height: 2
        }
        Item {
            visible: !sheet.bare
            width: parent.width
            height: answers.height
            UButton {
                objectName: "link"
                visible: sheet.link !== ""
                x: -7
                kind: "quiet"
                text: sheet.link
                onClicked: sheet.linked()
            }
            UText {
                objectName: "why"
                visible: text !== "" && !sheet.ready && sheet.link === ""
                width: parent.width - answers.width - 12
                anchors.verticalCenter: answers.verticalCenter
                text: sheet.why
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Row {
                id: answers
                anchors.right: parent.right
                spacing: 8
                UButton {
                    id: no
                    objectName: "no"
                    text: sheet.backs ? qsTr("Back") : sheet.leave
                    onClicked: sheet.backs ? sheet.back() : sheet.reject()
                }
                UButton {
                    id: yes
                    objectName: "yes"
                    visible: text !== ""
                    kind: sheet.danger ? "danger" : "main"
                    text: sheet.verb
                    enabled: sheet.ready
                    onClicked: sheet.stays ? sheet.submitted() : sheet.accept()
                }
            }
        }
    }
}
