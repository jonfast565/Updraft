import QtQuick

// One message over the page, with a way to put it away.
Rectangle {
    id: banner
    property string text
    property int tone: 1
    property string action
    property real air: 3     // over and under the text
    signal dismissed
    signal triggered
    visible: text !== ""
    implicitHeight: row.implicitHeight + 2 * air
    color: Theme.tints[tone]
    border {
        width: 1
        color: Theme.tones[tone]
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text
    Item {
        id: row
        implicitHeight: Math.max(words.height, close.height)
        anchors {
            left: parent.left
            right: parent.right
            verticalCenter: parent.verticalCenter
            leftMargin: Theme.pad
            rightMargin: 6
        }
        UIcon {
            id: mark
            anchors.verticalCenter: parent.verticalCenter
            name: banner.tone >= 4 ? UIcon.Alert : banner.tone === 3 ? UIcon.Check : UIcon.Info
            color: Theme.tones[banner.tone]
        }
        USelectable {
            id: words
            objectName: "bannerText"
            anchors {
                left: mark.right
                right: act.left
                margins: 8
                verticalCenter: parent.verticalCenter
            }
            text: banner.text
        }
        UButton {
            id: act
            objectName: "bannerAction"
            visible: text !== ""
            width: visible ? implicitWidth : 0
            anchors {
                right: close.left
                verticalCenter: parent.verticalCenter
            }
            kind: "quiet"
            text: banner.action
            onClicked: banner.triggered()
        }
        UIconButton {
            id: close
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            text: qsTr("Dismiss")
            glyph: UIcon.Cancel
            onClicked: banner.dismissed()
        }
    }
}
