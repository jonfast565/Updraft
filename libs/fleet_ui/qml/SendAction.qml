pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// Install, roll back and the like: a product and a version at most.
Column {
    id: fields
    required property ActionForm form
    spacing: 8
    FormField {
        visible: fields.form.takesProduct
        width: parent.width
        label: qsTr("Product")
        USelect { objectName: "product"; width: parent.width; model: fields.form.products; currentIndex: fields.form.products.indexOf(fields.form.product); displayText: currentIndex < 0 ? qsTr("Choose") : currentText; Accessible.name: qsTr("Product"); onActivated: fields.form.product = currentText }
    }
    FormField {
        visible: fields.form.takesVersion
        width: parent.width
        label: qsTr("Version")
        problem: fields.form.versionProblem
        Row {
            width: parent.width
            spacing: 8
            UField { objectName: "version"; width: 180; text: fields.form.version; placeholderText: "2.1.0"; wrong: fields.form.versionProblem !== ""; Accessible.name: qsTr("Version"); onTextEdited: fields.form.version = text }
            Repeater {
                model: fields.form.versions.slice(0, 4)
                UButton { required property string modelData; objectName: "version-" + modelData; kind: "quiet"; text: modelData; Accessible.name: qsTr("Version %1").arg(modelData); onClicked: fields.form.version = modelData }
            }
        }
    }
}
