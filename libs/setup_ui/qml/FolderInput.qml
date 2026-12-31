import QtQuick
import Updraft.Style

// A folder, typed or picked.
Item {
    id: input
    property string path
    property string name
    property string problem
    property string key                  // for the names of its two parts
    readonly property Item field: line
    signal typed(string path)
    signal browse
    width: parent?.width ?? 0
    height: line.height
    UField {
        id: line
        objectName: input.key
        anchors {
            left: parent.left
            right: pick.left
            rightMargin: 8
        }
        text: input.path
        wrong: input.problem !== ""
        Accessible.name: input.name
        Accessible.description: input.problem
        onTextEdited: input.typed(text)
    }
    UButton {
        id: pick
        objectName: "browse:" + input.key
        anchors.right: parent.right
        glyph: UIcon.Folder
        text: qsTranslate("QObject", "Browse…")
        Accessible.name: text + " " + input.name
        onClicked: input.browse()
    }
}
