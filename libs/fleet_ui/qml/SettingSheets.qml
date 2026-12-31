pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Settings
import Updraft.Style

// What Settings asks: one value, for whom else, and what a person is about to approve.
Item {
    id: sheets
    required property MachineSettingsDesk desk
    readonly property SettingForm form: desk.form
    readonly property real most: (T.Overlay.overlay?.width ?? 600) - 40
    readonly property real tall: (T.Overlay.overlay?.height ?? 600) - 190
    SettingSheet {
        form: sheets.form
        most: sheets.most
        tall: sheets.tall
    }
    USheet {
        id: whom
        objectName: "placeSheet"
        title: qsTr("Settings for")
        width: Math.min(460, sheets.most)
        first: seek
        Connections {
            target: sheets.desk
            function onOfferWanted(): void {
                whom.open();
            }
        }
        UChoice {
            objectName: "placeKinds"
            width: parent.width
            name: qsTr("Kind")
            options: [qsTr("Categories"), qsTr("Groups"), qsTr("Machines")]
            current: sheets.desk.offerKind
            onPicked: index => sheets.desk.offerKind = index
        }
        UField {
            id: seek
            objectName: "placeSearch"
            width: parent.width
            placeholderText: qsTr("Search")
            text: sheets.desk.offerSearch
            Accessible.name: qsTr("Search")
            onTextEdited: sheets.desk.offerSearch = text
            Keys.onDownPressed: offers.forceActiveFocus(Qt.TabFocusReason)
        }
        Item {
            width: parent.width
            height: Math.min(260, sheets.tall - 40)
            ListView {
                id: offers
                objectName: "placeOffers"
                anchors.fill: parent
                clip: true
                activeFocusOnTab: true
                boundsBehavior: Flickable.StopAtBounds
                model: sheets.desk.offers
                Accessible.role: Accessible.List
                Accessible.name: qsTr("For whom")
                T.ScrollBar.vertical: UScroll {}
                function pick(key: string): void {
                    whom.accept();
                    sheets.desk.place = key;
                }
                Keys.onReturnPressed: {
                    if (currentItem) {
                        pick((currentItem as UListRow).key);
                    }
                }
                Keys.onEnterPressed: {
                    if (currentItem) {
                        pick((currentItem as UListRow).key);
                    }
                }
                delegate: UListRow {
                    required text
                    required line
                    required property int index
                    objectName: "offer-" + key
                    ring: offers.activeFocus
                    selected: offers.activeFocus && ListView.isCurrentItem
                    onClicked: offers.pick(key)
                }
            }
            UText {
                objectName: "noOffer"
                width: parent.width
                visible: text !== ""
                text: sheets.desk.noOffer
                color: Theme.muted
            }
        }
    }
    USheet {
        id: approve
        objectName: "approveSettingsSheet"
        title: qsTr("Approve settings")
        words: qsTr("These can make a machine run a program, get software from somewhere else or give somebody administrator rights. Check them first.")
        width: Math.min(600, sheets.most)
        stays: true
        verb: qsTr("Approve")
        first: lines
        onSubmitted: sheets.desk.approve()
        onClosed: sheets.desk.dropApproving()
        Connections {
            target: sheets.desk
            function onApproveWanted(): void {
                approve.open();
            }
            function onApproveDone(): void {
                approve.close();
            }
        }
        UText {
            objectName: "approveRest"
            width: parent.width
            visible: text !== ""
            text: sheets.desk.approveRest
        }
        UText {
            objectName: "approveDoubt"
            width: parent.width
            visible: text !== ""
            text: sheets.desk.approveDoubt
            color: Theme.tones[4]
        }
        ListView {
            id: lines
            objectName: "toApprove"
            width: parent.width
            height: Math.min(contentHeight, sheets.tall - 30)
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: true
            boundsBehavior: Flickable.StopAtBounds
            model: sheets.desk.approving
            Accessible.role: Accessible.List
            Accessible.name: qsTr("What you would approve")
            T.ScrollBar.vertical: UScroll {}
            delegate: Item {
                id: one
                required property string text
                required property string value
                required property string line
                width: ListView.view.width
                height: said.height + 13
                Accessible.role: Accessible.ListItem
                Accessible.name: [text, value, line].filter(s => s !== "").join(", ")
                Column {
                    id: said
                    y: 6
                    width: parent.width - 12
                    UText {
                        width: parent.width
                        text: one.line === "" ? one.text : qsTr("%1 (%2)").arg(one.text).arg(one.line)
                        font.weight: Font.DemiBold
                        Accessible.ignored: true
                    }
                    UText {
                        width: parent.width
                        text: one.value
                        font.family: Theme.mono
                        font.pixelSize: Theme.small
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        Accessible.ignored: true
                    }
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }
        }
    }
}
