import QtQuick

// Under a sidebar: which version of Updraft this is, and the button that folds the sidebar to its icons.
Item {
    id: foot
    property bool narrow: false
    property bool folds: true
    signal foldAsked
    implicitHeight: narrow && folds ? fold.height + 20 : Theme.control
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    UVersion {
        narrow: foot.narrow
        x: foot.narrow ? (parent.width - width) / 2 : Theme.pad
        anchors {
            bottom: parent.bottom
            bottomMargin: (Theme.control - height) / 2 - (foot.narrow && foot.folds ? 4 : 0)
        }
    }
    UIconButton {
        id: fold
        objectName: "foldSidebar"
        visible: foot.folds
        x: foot.narrow ? (parent.width - width) / 2 : parent.width - width - 4
        y: 1
        implicitHeight: Theme.control - 1
        glyph: foot.narrow ? UIcon.Forward : UIcon.Back
        text: foot.narrow ? qsTr("Show names") : qsTr("Show only icons")
        onClicked: foot.foldAsked()
    }
}
