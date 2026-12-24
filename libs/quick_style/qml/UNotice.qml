import QtQuick

// A small window that comes up by itself and stays above the others: one matter, what follows from it, and the answers.
Window {
    id: notice
    property int glyph: UIcon.Info
    property int tone: 2
    property string headline
    property string words
    property string more      // the longer explanation, for who asks
    property string foot      // beside the buttons
    default property alias buttons: answers.data
    property bool told: false
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowStaysOnTopHint
    color: Theme.page
    readonly property int wide: Math.max(520, below.implicitWidth + answers.implicitWidth + 72)
    readonly property int tall: body.implicitHeight + 44
    width: wide
    height: tall
    minimumWidth: wide
    maximumWidth: wide
    minimumHeight: tall
    maximumHeight: tall
    Item {
        id: body
        x: 24
        y: 24
        width: notice.wide - 48
        implicitHeight: top.height + 20 + answers.height
        Item {
            id: top
            width: parent.width
            height: Math.max(48, text.height)
            Rectangle {
                id: mark
                width: 48; height: 48; radius: 12
                color: Theme.tints[notice.tone]
                UIcon { anchors.centerIn: parent; width: 26; height: 26; name: notice.glyph; color: Theme.tones[notice.tone] }
            }
            Column {
                id: text
                anchors { left: mark.right; leftMargin: 16; right: parent.right }
                spacing: 8
                UText { objectName: "headline"; width: parent.width; text: notice.headline; font.pixelSize: Theme.title; font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
                UText { objectName: "details"; width: parent.width; text: notice.words; lineHeight: 1.15 }
                UButton { objectName: "more"; visible: notice.more !== "" && !notice.told; x: -8; kind: "quiet"; glyph: UIcon.Info; text: qsTr("Why?"); onClicked: notice.told = true }
                UText { visible: notice.told; width: parent.width; text: notice.more; color: Theme.muted }
            }
        }
        UText { id: below; objectName: "countdown"; anchors { left: parent.left; verticalCenter: answers.verticalCenter } text: notice.foot; color: Theme.muted; wrapMode: Text.NoWrap }
        Row { id: answers; anchors { right: parent.right; top: top.bottom; topMargin: 20 } spacing: 8 }
    }
}
