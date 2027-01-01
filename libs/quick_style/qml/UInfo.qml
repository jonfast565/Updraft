import QtQuick
import QtQuick.Templates as T

// The longer explanation, for who asks.
UIconButton {
    id: info
    property string about          // what it explains: its heading
    property string words
    property var points: []        // or as a list
    property string article         // the article that goes on from here
    glyph: UIcon.Info
    text: qsTr("About %1").arg(about)
    onClicked: bubble.visible ? bubble.close() : bubble.open()
    T.Popup {
        id: bubble
        objectName: "bubble"
        y: info.height + 4
        x: info.width - width
        width: 320
        implicitHeight: contentItem.implicitHeight + 2 * padding   // the template has none, and the background would be flat
        margins: 8
        padding: 10
        popupType: T.Popup.Item
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
        contentItem: Column {
            spacing: 4
            UText {
                objectName: "bubbleAbout"
                width: parent.width
                text: info.about.charAt(0).toUpperCase() + info.about.slice(1)
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            UText {
                visible: text !== ""
                width: parent.width
                text: info.words
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            UPoints {
                visible: info.points.length > 0
                width: parent.width
                points: info.points
            }
            UButton {
                objectName: "bubbleMore"
                visible: info.article !== "" && HelpDoor.there
                x: -7
                kind: "quiet"
                text: qsTr("More")
                Accessible.name: qsTr("More about %1").arg(info.about)
                onClicked: {
                    bubble.close();
                    HelpDoor.open(info.article);
                }
            }
        }
        background: Rectangle {
            color: Theme.raised
            border.width: 1
            border.color: Theme.edge
        }
    }
}
