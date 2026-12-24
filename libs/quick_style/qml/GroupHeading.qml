import QtQuick

// The name of a group of rows.
UText {
    width: ListView.view ? ListView.view.width : implicitWidth
    leftPadding: 18
    topPadding: 14
    bottomPadding: 6
    font.pixelSize: Theme.small
    font.weight: Font.DemiBold
    color: Theme.muted
    Accessible.role: Accessible.Heading
    Accessible.name: text
}
