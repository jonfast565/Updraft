pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

PageView {
    id: view
    required property SectionsPage page
    Column {
        width: parent.width
        spacing: 2
        Repeater {
            model: view.page.choices
            UCheck {
                required property SectionChoice modelData
                objectName: "section-" + modelData.key
                width: parent.width
                text: modelData.name
                hint: modelData.note
                enabled: !modelData.fixed
                on: modelData.on
                onClicked: modelData.on = !modelData.on
            }
        }
    }
}
