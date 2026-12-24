import QtQuick
import QtQuick.Templates as T

// A field of several lines. Tab goes on to the next control.
T.TextArea {
    id: area
    property bool wrong: false
    implicitWidth: 240
    implicitHeight: Math.max(64, contentHeight + topPadding + bottomPadding)
    leftPadding: 8
    rightPadding: 8
    topPadding: 6
    bottomPadding: 6
    textFormat: TextEdit.PlainText
    wrapMode: TextEdit.Wrap
    font.pixelSize: Theme.body
    color: Theme.ink
    selectionColor: Theme.accent
    selectedTextColor: Theme.onAccent
    selectByMouse: true
    Keys.onTabPressed: nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason)   // asked for then: what follows comes and goes
    Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
    background: Rectangle {
        color: Theme.page
        border.width: area.activeFocus ? 2 : 1
        border.color: area.wrong ? Theme.tones[5] : area.activeFocus ? Theme.accent : Theme.edge
    }
}
