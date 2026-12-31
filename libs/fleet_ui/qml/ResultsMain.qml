pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Forms

// What a push, or a staged rollout, came to on all its machines.
T.ApplicationWindow {
    id: win
    required property ResultsBoard board
    title: board.title === qsTr("Results") ? board.title : qsTr("%1 – Results").arg(board.title)
    width: 980
    height: 700
    minimumWidth: 720
    minimumHeight: 440
    color: Theme.page
    font.pixelSize: Theme.body
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    UHelpKey {
        where: "console.results"
    }
    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: body.find()
    }
    Shortcut {
        sequences: [StandardKey.Save]
        enabled: win.board.canSave
        onActivated: win.board.save()
    }

    ResultsBody {
        id: body
        anchors.fill: parent
        board: win.board
    }
    UWaiting {
        objectName: "working"
        z: 2
        width: parent.width
        on: Activity.on
        name: qsTr("Working")
    }
}
