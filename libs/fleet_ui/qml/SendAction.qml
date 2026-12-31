pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.Forms

// Install, roll back and the like: a product and a version at most.
Column {
    id: fields
    required property ActionForm form
    spacing: 8
    FormField {
        visible: fields.form.takesProduct
        width: parent.width
        label: qsTr("Product")
        USelect {
            objectName: "product"
            width: parent.width
            model: fields.form.products
            currentIndex: fields.form.products.indexOf(fields.form.product)
            displayText: currentIndex < 0 ? qsTr("Choose") : currentText
            Accessible.name: qsTr("Product")
            onActivated: fields.form.product = currentText
        }
    }
    FormField {
        visible: fields.form.takesVersion
        width: parent.width
        label: qsTr("Version")
        problem: fields.form.versionProblem
        SuggestField {
            objectName: "version"
            width: parent.width
            name: qsTr("Version")
            placeholder: "2.1.0"
            options: fields.form.versions
            text: fields.form.version
            wrong: fields.form.versionProblem !== ""
            onEdited: text => fields.form.version = text
        }
    }
}
