import QtQuick
import Updraft.Style

Window {
    id: view
    required property Preparing preparing
    title: qsTranslate("QObject", "Setup")
    flags: Qt.Dialog | Qt.CustomizeWindowHint | Qt.WindowTitleHint
    width: 340
    height: 74
    color: Theme.page
    UText {
        id: words
        objectName: "preparing"
        x: 16
        y: 14
        width: parent.width - 32
        text: view.preparing.words
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
    }
    UBar {
        x: 16
        anchors {
            top: words.bottom
            topMargin: 8
        }
        width: parent.width - 32
        value: view.preparing.value
        name: view.title
    }
}
