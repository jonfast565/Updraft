import QtQuick
import QtQuick.Templates as T

// Asks one thing over the window. `verb` names what the button does; Cancel has the keyboard when it cannot be undone.
T.Dialog {
    id: sheet
    property string verb
    property string words
    property bool danger: false
    property bool ready: true
    default property alias fields: slot.data
    anchors.centerIn: T.Overlay.overlay
    popupType: T.Popup.Item
    modal: true
    dim: true
    focus: true
    padding: 24
    width: Math.min(420, (T.Overlay.overlay?.width ?? 460) - 40)
    implicitHeight: body.implicitHeight + 2 * padding
    closePolicy: T.Popup.CloseOnEscape
    onOpened: (danger || slot.children.length === 0 ? (danger ? no : yes) : slot.children[0]).forceActiveFocus(Qt.TabFocusReason)
    T.Overlay.modal: Rectangle { color: Theme.dark ? "#99060b16" : "#6614233b" }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.quick } }
    background: Rectangle { radius: 14; color: Theme.raised; border.width: 1; border.color: Theme.line }
    contentItem: Column {
        id: body
        spacing: 12
        UText { width: parent.width; text: sheet.title; font.pixelSize: Theme.title; font.weight: Font.DemiBold }
        UText { width: parent.width; visible: text !== ""; text: sheet.words; color: Theme.muted }
        Column { id: slot; width: parent.width; spacing: 12 }
        Item { width: 1; height: 4 }
        Row {
            anchors.right: parent.right
            spacing: 8
            UButton { id: no; objectName: "no"; text: qsTr("Cancel"); onClicked: sheet.reject() }
            UButton { id: yes; objectName: "yes"; kind: sheet.danger ? "danger" : "main"; text: sheet.verb; enabled: sheet.ready; onClicked: sheet.accept() }
        }
    }
}
