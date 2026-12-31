import QtQuick
import Updraft.Style

// Install now, or later, or not; the rest is in the menu.
Flow {
    id: row
    required property ProductPage page
    spacing: 8
    UButton {
        objectName: "install"
        kind: "main"
        visible: row.page.mainText !== ""
        text: row.page.mainText
        enabled: row.page.open
        onClicked: row.page.act()
    }
    UButton {
        id: later
        objectName: "later"
        visible: row.page.canWait
        text: row.page.offersWindow ? qsTr("Later") : qsTr("Later…")
        menu: row.page.offersWindow
        enabled: row.page.open
        onClicked: row.page.offersWindow ? times.popup(later, 0, later.height + 4) : row.page.begin(ProductPage.Later)
        UMenu {
            id: times
            UMenuItem {
                objectName: "inWindow"
                text: qsTr("In the next maintenance window")
                onTriggered: row.page.installInWindow()
            }
            UMenuItem {
                objectName: "atTime"
                text: qsTr("Pick a time…")
                onTriggered: row.page.begin(ProductPage.Later)
            }
        }
    }
    UButton {
        objectName: "skip"
        visible: row.page.canSkip
        text: qsTr("Skip…")
        Accessible.name: qsTr("Skip this version…")
        enabled: row.page.open
        onClicked: row.page.begin(ProductPage.Skip)
    }
    UButton {
        id: more
        objectName: "more"
        visible: row.page.product
        text: row.page.mainText === "" ? qsTr("Manage") : ""
        menu: row.page.mainText === ""
        glyph: row.page.mainText === "" ? UIcon.None : UIcon.More
        leftPadding: row.page.mainText === "" ? 11 : 6
        Accessible.name: qsTr("More for %1").arg(row.page.name)
        onClicked: rest.popup(more, 0, more.height + 4)
        UMenu {
            id: rest
            objectName: "moreMenu"
            UMenuItem {
                objectName: "rollBack"
                glyph: UIcon.Rollback
                text: row.page.rollBackText
                enabled: row.page.rollBackHeld === ""
                why: row.page.rollBackHeld
                onTriggered: row.page.begin(ProductPage.RollBack)
            }
            UMenuItem {
                objectName: "channel"
                glyph: UIcon.Channel
                text: qsTr("Channel…")
                enabled: row.page.channelHeld === ""
                why: row.page.channelHeld
                onTriggered: row.page.begin(ProductPage.Channel)
            }
            UMenuItem {
                objectName: "repair"
                glyph: UIcon.Shield
                text: qsTr("Repair")
                enabled: row.page.canRepair
                why: qsTr("Nothing that can be repaired is installed.")
                onTriggered: row.page.repair()
            }
            UMenuItem {
                objectName: "change"
                glyph: UIcon.Settings
                text: qsTr("Change…")
                enabled: row.page.canChange
                why: qsTr("Its setup cannot change it.")
                onTriggered: row.page.change()
            }
        }
    }
}
