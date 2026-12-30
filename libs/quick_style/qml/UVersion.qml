import QtQuick

// Which version of Updraft this is, small, at the bottom of a sidebar or in a corner.
UText {
    property bool narrow: false   // only the number
    readonly property string full: qsTr("Updraft %1").arg(Theme.version)
    objectName: "updraftVersion"
    text: narrow ? Theme.version : full
    Accessible.name: full
    color: Theme.muted
    font.pixelSize: Theme.small
    wrapMode: Text.NoWrap
}
