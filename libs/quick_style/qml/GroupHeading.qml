import QtQuick

// The name of a group of rows.
UText {
    width: ListView.view ? ListView.view.width : implicitWidth
    leftPadding: Theme.pad
    topPadding: 8
    bottomPadding: 3
    font.pixelSize: Theme.body
    font.weight: Font.DemiBold
    color: Theme.muted
    Accessible.role: Accessible.Heading
    Accessible.name: text
}
