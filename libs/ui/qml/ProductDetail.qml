import QtQuick
import QtQuick.Templates as T
import Updraft.Style

Item {
    id: view
    required property AgentDesk desk
    readonly property ProductPage page: desk.page

    UEmpty {
        objectName: "nothing"
        anchors.fill: parent
        visible: view.page.empty && !view.desk.loading && !view.desk.updates.anything   // else the search shows none: the list says so
        glyph: view.desk.online ? UIcon.Package : view.desk.managed ? UIcon.Shield : UIcon.Power
        title: view.desk.offTitle
        text: view.desk.offText
        action: view.desk.canCheck ? qsTr("Check for updates") : ""
        onTriggered: view.desk.check()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: !view.page.empty
        contentHeight: column.height + Theme.pad
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: column
            width: flick.width
            ProductBand {
                width: parent.width
                page: view.page
            }
            Column {
                x: Theme.pad
                width: parent.width - 2 * Theme.pad
                topPadding: 10
                spacing: 10
                UText {
                    objectName: "info"
                    width: parent.width
                    visible: text !== ""
                    text: view.page.info
                    color: Theme.muted
                }
                WorkRow {
                    width: parent.width
                    visible: view.page.working
                    page: view.page
                }
                ActionRow {
                    width: parent.width
                    visible: !view.page.working
                    page: view.page
                }
                Column {
                    visible: view.page.hasNotes
                    width: parent.width
                    topPadding: 2
                    spacing: 5
                    UText {
                        text: qsTr("What's new")
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    UNotes {
                        width: Math.min(parent.width, 620)
                        visible: view.page.notes !== ""
                        markdown: view.page.notes
                    }
                    UText {
                        visible: view.page.notes === ""
                        text: qsTr("The publisher gave no release notes.")
                        color: Theme.muted
                    }
                }
                InstallLog {
                    width: parent.width
                    page: view.page
                }
            }
        }
    }
}
