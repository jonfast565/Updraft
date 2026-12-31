pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

PageView {
    id: view
    required property WelcomePage page
    UText {
        width: parent.width
        text: view.page.advice
    }
    UText {
        objectName: "installs"
        width: parent.width
        visible: text !== ""
        text: view.page.installs
    }
    Column {
        objectName: "requirements"
        width: parent.width
        visible: view.page.missing.length > 0
        spacing: 4
        Item {
            width: parent.width
            height: lacks.height
            UIcon {
                id: mark
                width: 16
                height: 16
                name: UIcon.Alert
                color: Theme.tones[5]
            }
            UText {
                id: lacks
                anchors {
                    left: mark.right
                    leftMargin: 6
                    right: parent.right
                }
                text: qsTranslate("QObject", "This computer does not meet the requirements:")
                color: Theme.tones[5]
                font.weight: Font.DemiBold
            }
        }
        Repeater {
            model: view.page.missing
            USelectable {
                required property string modelData
                x: 22
                width: parent.width - x
                text: modelData
                activeFocusOnTab: false
            }
        }
    }
}
