pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The script, its wizard pages and what it requires.
FocusScope {
    id: side
    required property IdeDesk desk
    property bool narrow: false
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Parts of the installer")
    NavItem {
        id: script
        objectName: "script-place"
        y: 8
        width: parent.width
        narrow: side.narrow
        glyph: UIcon.Details
        text: qsTr("Script")
        checked: side.desk.place === IdeDesk.Script
        onClicked: side.desk.showScript()
    }
    NavItem {
        id: needs
        objectName: "needs-place"
        anchors.top: script.bottom
        width: parent.width
        narrow: side.narrow
        glyph: UIcon.Computer
        text: qsTr("Requirements")
        checked: side.desk.place === IdeDesk.Needs
        onClicked: side.desk.showNeeds()
    }
    GroupHeading {
        id: heading
        anchors.top: needs.bottom
        visible: !side.narrow
        width: parent.width
        text: qsTr("Wizard pages")
    }
    Rectangle {
        visible: side.narrow
        anchors {
            top: needs.bottom
            topMargin: 6
        }
        x: 8
        width: parent.width - 16
        height: 1
        color: Theme.line
    }
    Flickable {
        anchors {
            top: side.narrow ? needs.bottom : heading.bottom
            topMargin: side.narrow ? 13 : 0
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        contentHeight: pages.height + 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: pages
            width: parent.width
            Repeater {
                model: side.desk.pages.titles
                NavItem {
                    required property int index
                    required property string modelData
                    objectName: "page" + index
                    width: pages.width
                    narrow: side.narrow
                    glyph: UIcon.Window
                    text: modelData
                    checked: side.desk.place === IdeDesk.Pages && side.desk.pages.page === index
                    onClicked: side.desk.showPage(index)
                }
            }
            NavItem {
                objectName: "addPage"
                width: parent.width
                narrow: side.narrow
                glyph: UIcon.Package
                text: qsTr("Add page")
                Accessible.role: Accessible.Button
                onClicked: side.desk.addPage()
            }
        }
    }
}
