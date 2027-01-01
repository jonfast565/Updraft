import QtQuick

// A small window that comes up by itself and stays above the others: one matter, what follows from it, and the answers.
Window {
    id: notice
    property int glyph: UIcon.Info
    property int tone: 2
    property string headline
    property string words
    property var points: []   // the same as a list
    property string more      // the longer explanation, for who asks
    property string foot      // beside the buttons
    default property alias buttons: answers.data
    property bool told: false
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowStaysOnTopHint
    color: Theme.page
    readonly property int wide: Math.max(460, below.implicitWidth + answers.implicitWidth + 56)
    readonly property int tall: body.implicitHeight + 30
    width: wide
    height: tall
    minimumWidth: wide
    maximumWidth: wide
    minimumHeight: tall
    maximumHeight: tall
    // It comes up over other programs' windows, which can have the same colour.
    Rectangle {
        width: notice.wide
        height: notice.tall
        color: "transparent"
        border {
            width: 1
            color: Theme.edge
        }
    }
    Item {
        id: body
        x: 16
        y: 16
        width: notice.wide - 32
        implicitHeight: upper.height + 14 + answers.height
        Item {
            id: upper
            width: parent.width
            height: Math.max(32, said.height)
            Rectangle {
                id: mark
                width: 32
                height: 32
                color: Theme.tints[notice.tone]
                UIcon {
                    anchors.centerIn: parent
                    width: 20
                    height: 20
                    name: notice.glyph
                    color: Theme.tones[notice.tone]
                }
            }
            Column {
                id: said
                anchors {
                    left: mark.right
                    leftMargin: 12
                    right: parent.right
                }
                spacing: 5
                UText {
                    objectName: "headline"
                    width: parent.width
                    text: notice.headline
                    font.pixelSize: Theme.title
                    font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                UText {
                    objectName: "details"
                    visible: text !== ""
                    width: parent.width
                    text: notice.words
                    lineHeight: 1.15
                }
                UPoints {
                    objectName: "points"
                    visible: notice.points.length > 0
                    width: parent.width
                    points: notice.points
                }
                UButton {
                    objectName: "more"
                    visible: notice.more !== "" && !notice.told
                    x: -8
                    kind: "quiet"
                    glyph: UIcon.Info
                    text: qsTr("Why?")
                    onClicked: notice.told = true
                }
                UText {
                    visible: notice.told
                    width: parent.width
                    text: notice.more
                    color: Theme.muted
                }
            }
        }
        UText {
            id: below
            objectName: "countdown"
            anchors {
                left: parent.left
                verticalCenter: answers.verticalCenter
            }
            text: notice.foot
            color: Theme.muted
            wrapMode: Text.NoWrap
        }
        Row {
            id: answers
            anchors {
                right: parent.right
                top: upper.bottom
                topMargin: 14
            }
            spacing: 8
        }
    }
}
