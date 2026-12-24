import QtQuick
import Updraft.Style

PageView {
    id: view
    required property FolderPage page
    first: folder.field
    FormField {
        width: parent.width
        label: qsTranslate("QObject", "Folder")
        problem: view.page.problem
        hint: view.page.space
        FolderInput {
            id: folder
            key: "installDir"
            name: qsTranslate("QObject", "Folder")
            path: view.page.path
            problem: view.page.problem
            onTyped: path => view.page.path = path
            onBrowse: view.page.browse()
        }
    }
}
