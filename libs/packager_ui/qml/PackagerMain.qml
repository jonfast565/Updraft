pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

T.ApplicationWindow {
    id: win
    required property PackagerDesk desk
    signal quitAsked
    title: qsTr("Updraft Packager %1").arg(Theme.version)
    width: 640
    height: 600
    minimumWidth: 480
    minimumHeight: 380
    color: Theme.page
    font.pixelSize: Theme.body
    menuBar: Qt.platform.os === "osx" ? bar.createObject(win) as T.MenuBar : null

    Component {
        id: bar
        PackagerMenus {
            desk: win.desk
            onQuitAsked: win.quitAsked()
            onColorsAsked: colors.open()
        }
    }
    UHelpKey {
        where: "packager"
    }
    Shortcut {
        sequences: [StandardKey.Open]
        onActivated: win.desk.chooseFile()
    }
    Shortcut {
        sequence: "Ctrl+Shift+O"
        onActivated: win.desk.chooseFolder()
    }
    Shortcut {
        sequences: [StandardKey.New]
        onActivated: win.desk.startOver()
    }
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    Shortcut {
        sequences: [StandardKey.Quit]
        enabled: Qt.platform.os !== "osx"
        onActivated: win.quitAsked()
    }
    PackagerPane {
        anchors.fill: parent
        focus: true
        desk: win.desk
    }
    UColors {
        id: colors
    }
}
