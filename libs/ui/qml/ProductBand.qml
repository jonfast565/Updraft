import QtQuick
import Updraft.Style

// Who it is and where its version goes: the way fills while it is installed.
Rectangle {
    id: band
    required property ProductPage page
    readonly property bool moves: page.to !== "" || page.progress >= 0
    implicitHeight: head.height + (page.product ? lift.height + 34 : 0) + 44
    color: Theme.sky
    Item {
        id: head
        x: 28
        y: 24
        width: parent.width - 56
        height: Math.max(56, words.height)
        UTile { id: tile; width: 56; height: 56; name: band.page.name; hue: band.page.hue; glyph: band.page.product ? UIcon.None : UIcon.Activity }
        Column {
            id: words
            anchors { left: tile.right; leftMargin: 16; right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 6
            UText { objectName: "name"; width: parent.width; text: band.page.name; font.pixelSize: Theme.display; font.weight: Font.Bold; maximumLineCount: 3; elide: Text.ElideRight; wrapMode: Text.Wrap; Accessible.role: Accessible.Heading; Accessible.name: text }
            Row {
                spacing: 10
                UBadge { objectName: "badge"; text: band.page.state; tone: band.page.tone; color: Theme.page }
                UText { visible: band.page.channel !== ""; text: qsTr("%1 channel").arg(band.page.channel); font.pixelSize: Theme.small; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter }
            }
        }
    }
    Item {
        visible: band.page.product
        anchors { left: head.left; right: head.right; top: head.bottom; topMargin: 14 }
        height: lift.height + 24
        Accessible.role: Accessible.StaticText
        Accessible.name: band.page.to === "" ? qsTr("Version %1").arg(band.page.from) : qsTr("From %1 to %2").arg(band.page.from).arg(band.page.to)
        ULift {
            id: lift
            y: band.moves ? 12 : 0
            width: parent.width
            height: band.moves ? 96 : 40
            rise: band.page.rise
            value: band.page.progress
            color: Theme.accent
            track: Theme.dark ? "#4d6699" : "#b4cdf6"
            Behavior on value { enabled: band.page.progress > 0; NumberAnimation { duration: Theme.calm } }
        }
        UText {   // where it is now
            objectName: "from"
            x: 4
            y: !band.moves ? lift.height + 2 : 44
            text: band.moves ? band.page.from : ""
            font.pixelSize: Theme.title
            color: Theme.muted
        }
        UText {   // where it goes, or stays
            objectName: "to"
            anchors.right: parent.right
            anchors.rightMargin: 4
            y: !band.moves ? lift.height + 2 : band.page.rise < 0 ? 58 : 50
            text: band.moves ? band.page.to : band.page.from
            font.pixelSize: Theme.title
            font.weight: Font.Bold
        }
    }
}
