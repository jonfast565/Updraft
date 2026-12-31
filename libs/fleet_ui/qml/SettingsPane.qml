pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The section of Settings that is open.
Item {
    id: pane
    required property ConsoleDesk desk
    readonly property SettingsDesk settings: desk.settings
    readonly property Item focused: Window.activeFocusItem
    signal colorsAsked
    onFocusedChanged: reveal(focused)
    // What gets the keyboard is brought into view.
    function reveal(item: Item): void {
        let within = item;
        while (within && within !== all) {
            within = within.parent;
        }
        if (!within) {
            return;
        }
        const top = item.mapToItem(all, 0, 0).y, end = top + item.height + 24;
        if (top < flick.contentY + 8) {
            flick.contentY = Math.max(0, top - 24);
        } else if (end > flick.contentY + flick.height) {
            flick.contentY = Math.max(0, Math.min(end - flick.height, flick.contentHeight - flick.height));
        }
    }
    UText {
        id: header
        objectName: "settingsTitle"
        x: Theme.pad
        height: Theme.header
        verticalAlignment: Text.AlignVCenter
        text: pane.settings.title
        font.pixelSize: Theme.title
        font.weight: Font.Bold
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    Rectangle {
        y: Theme.header
        width: parent.width
        height: 1
        color: Theme.line
    }
    Flickable {
        id: flick
        anchors {
            fill: parent
            topMargin: Theme.header + 1
        }
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: flick.width
            bottomPadding: 16
            SettingsServer {
                visible: pane.settings.chosen === "server"
                width: parent.width
                desk: pane.desk
            }
            SettingsPublishing {
                visible: pane.settings.chosen === "publishing"
                width: parent.width
                form: pane.settings.publishing
            }
            SettingsAlerts {
                visible: pane.settings.chosen === "alerts"
                width: parent.width
                form: pane.settings.alerts
            }
            SettingsScreens {
                visible: pane.settings.chosen === "screens"
                width: parent.width
                desk: pane.settings
            }
            SettingsNotices {
                visible: pane.settings.chosen === "notifications"
                width: parent.width
                desk: pane.settings.notices
            }
            SettingsColors {
                visible: pane.settings.chosen === "colors"
                width: parent.width
                colors: pane.settings.colors
                onAsked: pane.colorsAsked()
            }
        }
    }
    Connections {
        target: pane.settings
        function onChosenChanged(): void {
            flick.contentY = 0;
        }
    }
}
