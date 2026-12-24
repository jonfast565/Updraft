import QtQuick
import QtQuick.Templates as T
import Updraft.Style

Item {
    id: view
    required property HistoryModel history
    UEmpty {
        anchors.fill: parent
        visible: !view.history.chosen
        glyph: UIcon.Clock
        title: qsTr("Nothing to show")
        text: qsTr("Installs and what the updater noted are kept here.")
    }
    Flickable {
        id: flick
        anchors.fill: parent
        visible: view.history.chosen
        contentHeight: column.height + 24
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: column
            width: flick.width
            Rectangle {
                width: parent.width
                height: head.height + 48
                color: Theme.sky
                Column {
                    id: head
                    x: 28
                    y: 24
                    width: parent.width - 56
                    spacing: 10
                    UText { objectName: "entryTitle"; width: parent.width; text: view.history.title; font.pixelSize: Theme.title; font.weight: Font.Bold; maximumLineCount: 4; elide: Text.ElideRight; Accessible.role: Accessible.Heading; Accessible.name: text }
                    Row {
                        spacing: 10
                        UBadge { text: view.history.result; tone: view.history.tone; color: Theme.page }
                        UText { text: view.history.about; font.pixelSize: Theme.small; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
            }
            Column {
                x: 28
                width: parent.width - 56
                topPadding: 20
                spacing: 16
                USelectable { objectName: "entryText"; width: parent.width; visible: text !== ""; text: view.history.text }
                UButton { objectName: "copyEntry"; text: qsTr("Copy"); glyph: UIcon.Copy; onClicked: view.history.copy() }
            }
        }
    }
}
