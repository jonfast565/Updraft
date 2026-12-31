pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The titles over list view: as many columns as fit, and a click sorts.
Item {
    id: titles
    required property SoftwareShelf shelf
    implicitHeight: 24
    readonly property var columns: {
        const all = [
            {
                column: SoftwareShelf.Name,
                title: qsTr("Name"),
                least: 130,
                order: 0
            },
            {
                column: SoftwareShelf.Status,
                title: qsTr("Status"),
                least: 116,
                order: 4
            },
            {
                column: SoftwareShelf.Version,
                title: qsTr("Version"),
                least: 76,
                order: 1
            },
            {
                column: SoftwareShelf.Category,
                title: qsTr("Category"),
                least: 118,
                order: 2
            },
            {
                column: SoftwareShelf.Publisher,
                title: qsTr("Publisher"),
                least: 110,
                order: 3
            }
        ];
        let room = width - 26 - 2 * Theme.pad;
        const shown = [];
        for (const c of all) {
            if (c.least > room && shown.length > 0) {
                break;
            }
            room -= c.least;
            shown.push(c);
        }
        const spare = Math.max(0, room);   // the name takes what is left
        return shown.map(c => ({
                    column: c.column,
                    title: c.title,
                    order: c.order,
                    width: c.least + (c.column === SoftwareShelf.Name ? spare : 0)
                })).sort((a, b) => a.order - b.order);
    }
    Row {
        x: Theme.pad + 26
        Repeater {
            model: titles.columns
            T.AbstractButton {
                id: head
                required property var modelData
                readonly property bool sorts: titles.shelf.sortColumn === modelData.column
                objectName: "sort" + modelData.column
                width: modelData.width
                height: 24
                text: modelData.title
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Keys.onReturnPressed: event => {
                    if (!event.isAutoRepeat) {
                        click();
                    }
                }
                Keys.onEnterPressed: event => {
                    if (!event.isAutoRepeat) {
                        click();
                    }
                }
                Accessible.role: Accessible.Button
                Accessible.name: sorts ? (titles.shelf.descending ? qsTr("%1, sorted downwards") : qsTr("%1, sorted upwards")).arg(text) : qsTr("Sort by %1").arg(text)
                onClicked: titles.shelf.sortBy(modelData.column)
                contentItem: Item {
                    UText {
                        id: said
                        anchors.verticalCenter: parent.verticalCenter
                        text: head.text
                        font.pixelSize: Theme.small
                        font.weight: Font.DemiBold
                        color: head.sorts || head.hovered ? Theme.ink : Theme.muted
                        wrapMode: Text.NoWrap
                    }
                    UIcon {
                        visible: head.sorts
                        anchors {
                            left: said.right
                            leftMargin: 3
                            verticalCenter: parent.verticalCenter
                        }
                        width: 12
                        height: 12
                        name: UIcon.Down
                        color: Theme.ink
                        rotation: titles.shelf.descending ? 0 : 180
                    }
                }
                background: Item {
                    UFocus {
                        anchors.margins: 0
                        shown: head.visualFocus
                    }
                }
            }
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
}
