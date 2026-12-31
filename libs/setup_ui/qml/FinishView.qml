import QtQuick
import Updraft.Style

PageView {
    id: view
    required property FinishPage page
    required property ActivityLog log
    Column {
        id: said
        width: parent.width
        spacing: 10
        Item {
            width: parent.width
            height: Math.max(mark.height, words.height)
            UIcon {
                id: mark
                objectName: "outcome"
                width: 18
                height: 18
                name: view.page.ok ? UIcon.Check : UIcon.Alert
                color: Theme.tones[view.page.ok ? 3 : 5]
            }
            USelectable {
                id: words
                objectName: "result"
                anchors {
                    left: mark.right
                    leftMargin: 8
                    right: parent.right
                }
                text: view.page.text
            }
        }
        UButton {
            objectName: "defaultApps"
            visible: view.page.offersDefaultApps
            text: qsTranslate("QObject", "Choose default app…")
            onClicked: view.page.chooseDefaultApp()
        }
    }
    LogView {
        visible: !view.page.ok
        width: parent.width
        height: Math.max(110, view.spare - said.height - 10)
        log: view.log
    }
}
