pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Catalog

// One product that machines have: how many of them which version, newest first.
Item {
    id: pane
    required property SoftwareDesk desk
    Keys.onEscapePressed: pane.desk.close()
    UIconButton {
        z: 1
        objectName: "closeProduct"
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
            x: Theme.pad
            width: flick.width - 2 * x
            topPadding: 12
            spacing: 8
            PackageHeading {
                width: parent.width - 30
                name: pane.desk.name
                picture: pane.desk.picture
                hue: pane.desk.hue
                glyph: pane.desk.glyph
                line: pane.desk.line
            }
            UText {
                objectName: "vendor"
                width: parent.width
                visible: text !== ""
                text: pane.desk.vendor
                color: Theme.muted
            }
            Flow {
                width: parent.width
                spacing: 8
                UButton {
                    objectName: "sendUpdate"
                    kind: "main"
                    text: pane.desk.sendText
                    Accessible.name: qsTr("%1, %2").arg(text).arg(pane.desk.name)
                    enabled: pane.desk.whyNot === ""
                    why: pane.desk.whyNot
                    onClicked: pane.desk.push()
                }
                UButton {
                    objectName: "offerProduct"
                    visible: !pane.desk.offered
                    text: qsTr("Add to catalogue…")
                    Accessible.name: qsTr("Add %1 to the catalogue").arg(pane.desk.name)
                    enabled: pane.desk.catalog.whyNot === ""
                    why: pane.desk.catalog.whyNot
                    onClicked: pane.desk.offer()
                }
            }
            UText {
                objectName: "whyNot"
                width: parent.width
                visible: text !== ""
                text: pane.desk.whyNot
                color: Theme.muted
                font.pixelSize: Theme.small
            }
            Column {
                x: -Theme.pad
                width: flick.width
                GroupHeading {
                    text: qsTr("Versions")
                }
                Repeater {
                    model: pane.desk.versions
                    Item {
                        id: row
                        required property string version
                        required property int machines
                        required property double share
                        required property string note
                        readonly property string said: machines === 1 ? qsTr("1 machine") : qsTr("%1 machines").arg(machines)
                        width: flick.width
                        height: Theme.row
                        Accessible.role: Accessible.StaticText
                        Accessible.name: [version, said, note].filter(s => s !== "").join(", ")
                        UText {
                            id: number
                            x: Theme.pad
                            y: 6
                            width: parent.width * 0.6 - x
                            text: row.note === "" ? row.version : qsTr("%1, %2").arg(row.version).arg(row.note)
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                        }
                        UText {
                            anchors {
                                right: parent.right
                                rightMargin: Theme.pad
                            }
                            y: 6
                            text: qsTr("%1, %2%").arg(row.said).arg(Math.round(row.share * 100))
                            color: Theme.muted
                            wrapMode: Text.NoWrap
                        }
                        Rectangle {
                            x: Theme.pad
                            anchors {
                                top: number.bottom
                                topMargin: 4
                            }
                            width: Math.max(2, (parent.width - 2 * x) * row.share)
                            height: 4
                            color: Theme.accent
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
    }
}
