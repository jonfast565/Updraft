import QtQuick
import Updraft.Style

PageView {
    id: view
    required property ProgressPage page
    required property ActivityLog log
    readonly property RunProgress run: page.progress
    Column {
        id: now
        width: parent.width
        spacing: 5
        UText {
            objectName: "progress:status"
            width: parent.width
            text: view.run.status === "" ? " " : view.run.status
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
            wrapMode: Text.NoWrap
        }
        UBar {
            objectName: "progress:overall"
            width: parent.width
            value: view.run.value
            name: view.page.title
        }
        UText {
            objectName: "progress:package"
            width: parent.width
            visible: view.run.several
            text: view.run.package
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
        }
        UBar {
            objectName: "progress:stepBar"
            width: parent.width
            visible: view.run.several
            value: view.run.part
            name: view.run.package
        }
        Item {
            width: parent.width
            height: time.height
            UText {
                id: step
                objectName: "progress:step"
                anchors {
                    left: parent.left
                    right: time.left
                    rightMargin: 12
                }
                text: view.run.step
                color: Theme.muted
                elide: Text.ElideMiddle
                wrapMode: Text.NoWrap
            }
            UText {
                id: time
                objectName: "progress:time"
                anchors.right: parent.right
                text: view.run.time
                color: Theme.muted
                wrapMode: Text.NoWrap
            }
        }
    }
    LogView {
        width: parent.width
        height: Math.max(110, view.spare - now.height - 10)
        log: view.log
    }
}
