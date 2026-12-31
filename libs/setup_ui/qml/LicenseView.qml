import QtQuick
import QtQuick.Templates as T
import Updraft.Style

PageView {
    id: view
    required property LicensePage page
    first: accept
    Rectangle {
        width: parent.width
        height: Math.max(120, view.spare - accept.height - 10)
        color: "transparent"
        border.width: 1
        border.color: Theme.line
        Flickable {
            id: flick
            anchors {
                fill: parent
                margins: 8
            }
            clip: true
            contentHeight: terms.height
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: UScroll {}
            USelectable {
                id: terms
                objectName: "license"
                width: flick.width - 12
                text: view.page.text
                Accessible.name: view.page.title
                Accessible.description: text
                onCursorRectangleChanged: flick.contentY = Math.max(0, Math.min(cursorRectangle.y, Math.max(flick.contentY, cursorRectangle.y + cursorRectangle.height - flick.height)))
            }
        }
    }
    UCheck {
        id: accept
        objectName: "accept"
        width: parent.width
        text: qsTranslate("QObject", "I accept the terms of the license")
        on: view.page.accepted
        onClicked: view.page.accepted = !view.page.accepted
    }
}
