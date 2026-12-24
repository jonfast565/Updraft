import QtQuick
import Updraft.Style

// Who it is, how it stands, and which version it has and gets. A line at the foot fills while it is installed.
Rectangle {
    id: band
    required property ProductPage page
    implicitHeight: Math.max(tile.height, words.height) + 20
    color: Theme.page
    UTile { id: tile; x: Theme.pad; anchors.verticalCenter: parent.verticalCenter; width: 36; height: 36; name: band.page.name; hue: band.page.hue; glyph: band.page.product ? UIcon.None : UIcon.Activity }
    Column {
        id: words
        anchors { left: tile.right; leftMargin: 10; right: parent.right; rightMargin: Theme.pad; verticalCenter: parent.verticalCenter }
        spacing: 2
        UText { objectName: "name"; width: parent.width; text: band.page.name; font.pixelSize: Theme.title; font.weight: Font.Bold; maximumLineCount: 3; elide: Text.ElideRight; wrapMode: Text.Wrap; Accessible.role: Accessible.Heading; Accessible.name: text }
        Flow {
            width: parent.width
            spacing: 8
            UText {
                objectName: "versions"
                visible: band.page.product && text !== ""
                text: band.page.to === "" ? band.page.from : band.page.from + " → " + band.page.to
                font.weight: Font.Medium
                wrapMode: Text.NoWrap
                Accessible.name: band.page.to === "" ? qsTr("Version %1").arg(band.page.from) : qsTr("From %1 to %2").arg(band.page.from).arg(band.page.to)
            }
            UBadge { objectName: "badge"; text: band.page.state; tone: band.page.tone }
            UText { visible: band.page.channel !== ""; text: qsTr("%1 channel").arg(band.page.channel); color: Theme.muted; wrapMode: Text.NoWrap }
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 3
        color: Theme.page
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
        Rectangle {
            visible: band.page.progress >= 0
            width: parent.width * Math.max(0, Math.min(1, band.page.progress))
            height: parent.height
            color: Theme.accent
            Behavior on width { enabled: band.page.progress > 0; NumberAnimation { duration: Theme.calm } }
        }
    }
}
