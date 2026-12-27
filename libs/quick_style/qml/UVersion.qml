import QtQuick

// Which version of Updraft this is, small and in a corner.
UText {
    objectName: "version"
    text: qsTr("Updraft %1").arg(Theme.version)
    color: Theme.muted
    font.pixelSize: Theme.small
    wrapMode: Text.NoWrap
}
