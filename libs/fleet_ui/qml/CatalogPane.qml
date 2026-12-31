pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Catalog

// One package of the catalogue: what people read about it, who gets it, and what can be done with it.
Item {
    id: pane
    required property CatalogDesk desk
    required property AssignDesk assigning
    Keys.onEscapePressed: pane.desk.close()
    UIconButton {
        z: 1
        objectName: "closePackage"
        anchors {
            right: parent.right
            rightMargin: 6
        }
        y: 6
        glyph: UIcon.Cancel
        text: qsTr("Close")
        onClicked: pane.desk.close()
    }
    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: all.height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            width: flick.width
            topPadding: 12
            spacing: 10
            PackageHeading {
                x: Theme.pad
                width: parent.width - x - 44
                name: pane.desk.name
                picture: pane.desk.picture
                hue: pane.desk.hue
                glyph: pane.desk.glyph
                line: pane.desk.publisher
                standing: pane.desk.standing
                tone: pane.desk.tone
            }
            UText {
                objectName: "packageSummary"
                x: Theme.pad
                width: parent.width - 2 * x
                visible: text !== ""
                text: pane.desk.summary
            }
            Flow {
                x: Theme.pad
                width: parent.width - 2 * x
                spacing: 8
                UButton {
                    objectName: "sendPackage"
                    kind: "main"
                    text: qsTr("Send…")
                    Accessible.name: qsTr("Send %1 to machines").arg(pane.desk.name)
                    enabled: pane.desk.whyNotSend === ""
                    why: pane.desk.whyNotSend
                    onClicked: pane.desk.send()
                }
                UButton {
                    objectName: "assignPackage"
                    visible: !pane.desk.withdrawn
                    text: qsTr("Assign…")
                    Accessible.name: qsTr("Assign %1 to machines").arg(pane.desk.name)
                    enabled: pane.assigning.whyNot === ""
                    why: pane.assigning.whyNot
                    onClicked: pane.assigning.create(pane.desk.chosen)
                }
                UButton {
                    objectName: "editPackage"
                    text: qsTr("Edit…")
                    Accessible.name: qsTr("Edit %1").arg(pane.desk.name)
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.edit()
                }
                UButton {
                    objectName: "withdrawPackage"
                    visible: !pane.desk.withdrawn
                    text: qsTr("Withdraw…")
                    Accessible.name: qsTr("Withdraw %1").arg(pane.desk.name)
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.withdraw()
                }
                UButton {
                    objectName: "removePackage"
                    kind: "quiet"
                    text: qsTr("Remove…")
                    Accessible.name: qsTr("Remove %1 from the catalogue").arg(pane.desk.name)
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.remove()
                }
            }
            UText {
                objectName: "whyNotSend"
                x: Theme.pad
                width: parent.width - 2 * x
                visible: text !== ""
                text: pane.desk.whyNotSend
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            UText {
                objectName: "whyNotEdit"
                x: Theme.pad
                width: parent.width - 2 * x
                visible: text !== "" && text !== pane.desk.whyNotSend
                text: pane.desk.whyNot
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Column {
                objectName: "packageReleases"
                visible: pane.desk.repository !== ""
                x: Theme.pad
                width: parent.width - 2 * x
                spacing: 6
                UWaiting {
                    objectName: "releasesWaiting"
                    width: parent.width
                    on: pane.desk.checking
                    name: qsTr("Looking on GitHub")
                }
                ToneNote {
                    objectName: "releaseLine"
                    width: parent.width
                    text: pane.desk.releaseLine
                    tone: pane.desk.releaseTone
                }
                Row {
                    spacing: 10
                    UButton {
                        id: check
                        objectName: "checkReleases"
                        text: qsTr("Check now")
                        Accessible.name: qsTr("Look for new releases on GitHub")
                        enabled: why === "" && !pane.desk.checking
                        why: pane.desk.whyNotCheck
                        onClicked: pane.desk.checkReleases()
                    }
                    UText {
                        objectName: "releasesLooked"
                        height: check.height
                        verticalAlignment: Text.AlignVCenter
                        text: pane.desk.checking ? qsTr("Looking on GitHub") : pane.desk.whyNotCheck !== "" ? pane.desk.whyNotCheck : pane.desk.looked
                        color: Theme.muted
                        font.pixelSize: Theme.small
                    }
                }
            }
            UNotes {
                objectName: "packageDescription"
                x: Theme.pad
                width: Math.min(parent.width - 2 * x, 620)
                visible: pane.desk.description !== ""
                markdown: pane.desk.description
                Accessible.name: qsTr("Description")
            }
            Column {
                width: parent.width
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Repeater {
                    model: pane.desk.facts
                    UFact {
                        required property var modelData
                        width: all.width
                        name: modelData.label
                        value: modelData.value
                    }
                }
            }
        }
    }
}
