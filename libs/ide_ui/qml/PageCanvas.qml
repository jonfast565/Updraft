pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Setup

// The page in a picture of the wizard. The arrow keys pick a field, with Alt they move it; a drag moves it, too.
FocusScope {
    id: canvas
    required property PagesDesk pages
    signal propertiesWanted
    activeFocusOnTab: true
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Fields of %1").arg(pages.heading)
    Accessible.description: qsTr("Alt and an arrow key move a field, Delete removes it, Return goes to its properties.")
    Accessible.focusable: true
    Keys.onPressed: event => {
        const alt = event.modifiers & Qt.AltModifier;
        const by = event.key === Qt.Key_Up ? -1 : event.key === Qt.Key_Down ? 1 : 0;
        event.accepted = true;
        if (by !== 0 && alt) {
            pages.moveBy(by);
        } else if (by !== 0) {
            pages.step(by);
        } else if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace) {
            pages.remove();
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            propertiesWanted();
        } else {
            event.accepted = false;
        }
    }
    // Its controls are a picture: nothing gets into them.
    function still(it: Item): void {
        it.activeFocusOnTab = false;
        it.Accessible.ignored = true;
        for (const c of it.children) {
            still(c);
        }
    }
    function reveal(): void {
        const row = fields.itemAt(pages.picked);
        if (!row) {
            return;
        }
        const top = row.mapToItem(shape, 0, 0).y;
        if (top < view.contentY + 8) {
            view.contentY = Math.max(0, top - 8);
        } else if (top + row.height > view.contentY + view.height - 8) {
            view.contentY = Math.min(Math.max(0, view.contentHeight - view.height), top + row.height + 8 - view.height);
        }
    }
    Connections {
        target: canvas.pages
        function onFilled(): void {
            Qt.callLater(canvas.reveal);
        }
    }

    Flickable {
        id: view
        onHeightChanged: canvas.reveal()
        anchors.fill: parent
        contentHeight: shape.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        T.ScrollBar.vertical: UScroll {}
        WheelHandler {
            onWheel: event => view.contentY = Math.max(0, Math.min(Math.max(0, view.contentHeight - view.height), view.contentY - event.angleDelta.y / 2))
        }
        Item {
            id: shape
            width: view.width
            height: Math.max(view.height, picture.height + 2 * Theme.pad)
            Rectangle {
                id: picture
                x: Math.round((parent.width - width) / 2)
                y: Theme.pad
                width: Math.min(560, parent.width - 2 * Theme.pad)
                height: caption.height + head.height + Math.max(200, body.height + 2 * Theme.pad) + foot.height
                color: Theme.page
                border.width: 1
                border.color: Theme.edge
                Item {
                    id: caption
                    width: parent.width
                    height: 28
                    UText {
                        objectName: "caption"
                        anchors.centerIn: parent
                        width: Math.min(implicitWidth, parent.width - 24)
                        text: canvas.pages.program
                        font.pixelSize: Theme.small
                        color: Theme.muted
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                }
                Item {
                    id: head
                    anchors.top: caption.bottom
                    width: parent.width
                    height: Math.max(52, heading.height + 18)
                    Rectangle {
                        id: tile
                        x: Theme.pad
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30
                        height: 30
                        color: "transparent"
                        border.width: 1
                        border.color: Theme.accent
                        UIcon {
                            anchors.centerIn: parent
                            width: 18
                            height: 18
                            name: UIcon.Package
                            color: Theme.accent
                        }
                    }
                    UText {
                        id: heading
                        objectName: "heading"
                        anchors {
                            left: tile.right
                            leftMargin: 10
                            right: parent.right
                            rightMargin: Theme.pad
                            verticalCenter: parent.verticalCenter
                        }
                        text: canvas.pages.heading
                        font.pixelSize: Theme.title
                        font.weight: Font.Bold
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                }
                Column {
                    id: body
                    anchors {
                        top: head.bottom
                        topMargin: Theme.pad
                        left: parent.left
                        right: parent.right
                        margins: 6
                    }
                    Repeater {
                        id: fields
                        model: canvas.pages.rows
                        Item {
                            id: row
                            required property int index
                            required property var modelData
                            readonly property bool on: index === canvas.pages.picked
                            objectName: "row" + index
                            width: body.width
                            height: drawn.height + 12
                            Accessible.role: Accessible.ListItem
                            Accessible.name: modelData.name
                            Accessible.selected: on
                            Component.onCompleted: canvas.still(drawn)
                            Rectangle {
                                anchors.fill: parent
                                color: row.on ? Theme.selected : over.at === row.index ? Theme.hover : "transparent"
                                border.width: row.on ? (canvas.activeFocus ? 2 : 1) : 0
                                border.color: Theme.accent
                            }
                            Column {
                                id: drawn
                                x: 8
                                y: 6
                                width: parent.width - 16
                                spacing: 2
                                ScriptFieldView {
                                    width: parent.width
                                    entry: row.modelData.entry as ScriptField
                                }
                                UText {
                                    width: parent.width
                                    visible: text !== ""
                                    text: row.modelData.note
                                    font.pixelSize: Theme.small
                                    color: Theme.muted
                                }
                            }
                        }
                    }
                }
                Rectangle {
                    id: mark
                    visible: over.to >= 0
                    x: 6
                    width: parent.width - 12
                    height: 2
                    color: Theme.accent
                }
                Item {
                    id: foot
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 46
                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Row {
                        anchors {
                            right: parent.right
                            rightMargin: Theme.pad
                            verticalCenter: parent.verticalCenter
                        }
                        spacing: 8
                        Component.onCompleted: canvas.still(this)
                        UButton {
                            text: qsTranslate("QObject", "Cancel")
                        }
                        UButton {
                            text: qsTranslate("QObject", "< Back")
                        }
                        UButton {
                            kind: "main"
                            text: qsTranslate("QObject", "Next >")
                        }
                    }
                }
                MouseArea {   // over all of it: the rows may be made anew while one is pressed
                    id: over
                    property int at: -1        // the row under the pointer
                    property int to: -1        // where a dragged one would go
                    property real from: 0
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    function rowAt(y: real): int {
                        const inside = mapToItem(body, 0, y).y;
                        for (let i = 0; i < fields.count; ++i) {
                            const r = fields.itemAt(i);
                            if (r && inside >= r.y && inside < r.y + r.height) {
                                return i;
                            }
                        }
                        return -1;
                    }
                    onExited: at = -1
                    onPressed: event => {
                        const hit = rowAt(event.y);
                        canvas.forceActiveFocus(Qt.MouseFocusReason);
                        from = event.y;
                        to = -1;
                        if (hit >= 0) {
                            canvas.pages.pick(hit);
                        }
                        at = hit;
                    }
                    onPositionChanged: event => {
                        const hit = rowAt(event.y);
                        if (!pressed) {
                            at = hit;
                            return;
                        }
                        if (at < 0 || (to < 0 && Math.abs(event.y - from) < 8)) {
                            return;
                        }
                        to = hit >= 0 ? hit : mapToItem(body, 0, event.y).y < 0 ? 0 : fields.count - 1;
                        const r = fields.itemAt(to);
                        if (r) {
                            mark.y = r.mapToItem(picture, 0, to > canvas.pages.picked ? r.height : 0).y - 1;
                        }
                    }
                    onReleased: {
                        const wanted = to;
                        to = -1;
                        if (wanted >= 0) {
                            canvas.pages.moveTo(wanted);
                        }
                    }
                    onCanceled: to = -1
                    onDoubleClicked: {
                        if (at >= 0) {
                            canvas.propertiesWanted();
                        }
                    }
                }
            }
        }
    }
}
