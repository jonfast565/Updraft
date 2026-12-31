pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

PageView {
    id: view
    required property ScriptPage page
    signal again
    first: (fields.itemAt(0) as ScriptFieldView)?.input ?? null
    Column {
        width: parent.width
        spacing: 6
        enabled: !view.page.checking
        Repeater {
            id: fields
            model: view.page.fields
            ScriptFieldView {
                required property ScriptField modelData
                entry: modelData
                width: parent.width
                visible: modelData.shown
                onBrowse: view.page.browse(modelData)
            }
        }
    }
    UWaiting {
        objectName: "activation:waiting"
        width: parent.width
        on: view.page.checking
        name: view.page.status
    }
    UText {
        objectName: "activation:status"
        width: parent.width
        visible: text !== ""
        text: view.page.status
        color: Theme.muted
    }
    UText {
        objectName: "pageProblem"
        width: parent.width
        visible: text !== ""
        text: view.page.problem
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    UButton {
        objectName: "activation:retry"
        visible: view.page.mayRetry
        glyph: UIcon.Refresh
        text: qsTranslate("QObject", "Retry")
        onClicked: view.again()
    }
}
