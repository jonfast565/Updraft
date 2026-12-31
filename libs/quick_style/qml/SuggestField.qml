pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// A field that knows likely answers: they are listed under it while one types, and all of them behind its arrow. Any other
// text can be typed too.
FocusScope {
    id: suggest
    property string text
    property var options: []
    property string name
    property string placeholder
    property bool wrong: false
    property bool all: false     // the arrow asked for every one
    property int at: 0
    readonly property var fitting: all ? options : options.filter(o => o.toLowerCase().includes(suggest.text.trim().toLowerCase()) && o !== suggest.text)
    signal edited(string text)
    implicitWidth: 240
    implicitHeight: field.height
    function show(every: bool): void {
        all = every;
        at = 0;
        if (fitting.length > 0) {
            list.open();
        } else {
            list.close();
        }
    }
    function take(option: string): void {
        list.close();
        edited(option);
        field.forceActiveFocus();
    }
    UField {
        id: field
        objectName: suggest.objectName + "Field"
        focus: true
        width: parent.width
        rightPadding: arrow.visible ? arrow.width + 4 : 8
        text: suggest.text
        placeholderText: suggest.placeholder
        wrong: suggest.wrong
        Accessible.name: suggest.name
        onTextEdited: {
            suggest.edited(text);
            suggest.show(false);
        }
        onActiveFocusChanged: {
            if (!activeFocus) {
                list.close();
            }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Down) {
                if (list.opened) {
                    suggest.at = Math.min(suggest.at + 1, suggest.fitting.length - 1);
                } else {
                    suggest.show(true);
                }
            } else if (event.key === Qt.Key_Up && list.opened) {
                suggest.at = Math.max(0, suggest.at - 1);
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && list.opened) {
                suggest.take(suggest.fitting[suggest.at]);
            } else if (event.key === Qt.Key_Escape && list.opened) {
                list.close();
            } else {
                return;
            }
            event.accepted = true;
        }
    }
    UIconButton {
        id: arrow
        visible: suggest.options.length > 0
        anchors {
            right: parent.right
            verticalCenter: parent.verticalCenter
        }
        focusPolicy: Qt.NoFocus
        glyph: UIcon.Down
        text: qsTr("Known answers for %1").arg(suggest.name)
        onClicked: {
            const was = list.opened;
            field.forceActiveFocus();
            if (was) {
                list.close();
            } else {
                suggest.show(true);
            }
        }
    }
    T.Popup {
        id: list
        y: field.height + 2
        width: suggest.width
        height: Math.min(8, suggest.fitting.length) * 26 + 2
        padding: 1
        margins: 8
        popupType: T.Popup.Item
        closePolicy: T.Popup.CloseOnPressOutsideParent
        background: Rectangle {
            color: Theme.raised
            border.width: 1
            border.color: Theme.edge
        }
        contentItem: ListView {
            id: rows
            clip: true
            model: list.opened ? suggest.fitting : []
            currentIndex: suggest.at
            boundsBehavior: Flickable.StopAtBounds
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Known answers for %1").arg(suggest.name)
            T.ScrollBar.vertical: UScroll {}
            delegate: Rectangle {
                id: option
                required property string modelData
                required property int index
                width: rows.width
                height: 26
                color: index === suggest.at ? Theme.selected : "transparent"
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData
                Accessible.selected: index === suggest.at
                UText {
                    x: 8
                    width: parent.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: option.modelData
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                }
                HoverHandler {
                    onHoveredChanged: {
                        if (hovered) {
                            suggest.at = option.index;
                        }
                    }
                }
                TapHandler {
                    onTapped: suggest.take(option.modelData)
                }
            }
        }
    }
}
