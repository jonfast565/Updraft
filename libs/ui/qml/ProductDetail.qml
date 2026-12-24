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
        visible: view.page.empty && !view.desk.loading
        glyph: view.desk.online ? UIcon.Package : UIcon.Power
        title: view.desk.online ? qsTr("No managed software yet") : qsTr("The updater is not running")
        text: view.desk.online ? qsTr("Products show here once the update policy was read.") : qsTr("Start the Updraft service (updraftd). This window connects by itself.")
        action: view.desk.online && !view.desk.checking ? qsTr("Check for updates") : ""
        onTriggered: view.desk.check()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        visible: !view.page.empty
        contentHeight: column.height + 24
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: column
            width: flick.width
            ProductBand { width: parent.width; page: view.page }
            Column {
                x: 28
                width: parent.width - 56
                topPadding: 20
                spacing: 16
                UText { objectName: "info"; width: parent.width; visible: text !== ""; text: view.page.info; color: Theme.muted }
                WorkRow { width: parent.width; visible: view.page.working; page: view.page }
                ActionRow { width: parent.width; visible: !view.page.working; page: view.page }
                Column {
                    visible: view.page.hasNotes
                    width: parent.width
                    topPadding: 8
                    spacing: 8
                    UText { text: qsTr("What's new"); font.pixelSize: Theme.lead; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                    UNotes { width: Math.min(parent.width, 620); visible: view.page.notes !== ""; markdown: view.page.notes }
                    UText { visible: view.page.notes === ""; text: qsTr("The publisher gave no release notes."); color: Theme.muted }
                }
                InstallLog { width: parent.width; page: view.page }
            }
        }
    }
}
