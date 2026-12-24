pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// The script editor's menu bar on a Mac. Elsewhere the same is in the window (EditorBar).
T.MenuBar {
    id: menus
    required property EditorActions acts
    readonly property ScriptSource source: acts.source
    T.Menu {
        title: qsTr("File")
        T.MenuItem { action: menus.acts.fresh }
        T.Menu {
            id: starts
            title: qsTr("New from template")
            Instantiator {
                model: menus.source.templates
                T.MenuItem { required property int index; required property string modelData; text: modelData; onTriggered: menus.acts.docs.startFrom(index) }
                onObjectAdded: (index, object) => starts.insertItem(index, object as Item)
                onObjectRemoved: (index, object) => starts.removeItem(object as Item)
            }
        }
        T.MenuItem { action: menus.acts.load }
        T.Menu {
            id: lately
            title: qsTr("Open recent")
            enabled: menus.acts.docs.recent.length > 0
            Instantiator {
                model: menus.acts.docs.recent
                T.MenuItem { required property var modelData; text: qsTr("%1 – %2").arg(modelData.name).arg(modelData.folder); onTriggered: menus.acts.docs.openRecent(modelData.path) }
                onObjectAdded: (index, object) => lately.insertItem(index, object as Item)
                onObjectRemoved: (index, object) => lately.removeItem(object as Item)
            }
        }
        T.MenuItem { action: menus.acts.save }
        T.MenuItem { action: menus.acts.saveAs }
        T.MenuItem { action: menus.acts.shut }
    }
    T.Menu {
        title: qsTr("Edit")
        T.MenuItem { action: menus.acts.undo }
        T.MenuItem { action: menus.acts.redo }
        T.MenuItem { action: menus.acts.find }
        T.MenuItem { action: menus.acts.next }
        T.MenuItem { action: menus.acts.previous }
        T.MenuItem { action: menus.acts.replace }
        T.MenuItem { action: menus.acts.line }
        T.MenuItem { action: menus.acts.indent }
        T.MenuItem { action: menus.acts.unindent }
        T.MenuItem { action: menus.acts.comment }
        T.MenuItem { action: menus.acts.complete }
    }
    T.Menu {
        title: qsTr("View")
        T.MenuItem { action: menus.acts.larger }
        T.MenuItem { action: menus.acts.smaller }
        T.MenuItem { action: menus.acts.normal }
    }
    T.Menu {
        title: qsTr("Run")
        T.MenuItem { action: menus.acts.start }
        T.MenuItem { action: menus.acts.again }
        T.MenuItem { action: menus.acts.check }
    }
}
