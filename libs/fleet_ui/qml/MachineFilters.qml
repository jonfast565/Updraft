pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Which machines are listed: status, group, tag, or a condition in the rule language with what may come next offered.
T.Popup {
    id: box
    required property MachinesDesk desk
    readonly property var statuses: ["", "Online", "Stale", "Offline", "Attention"]
    property var offered: ({
            items: [],
            prefix: 0
        })
    width: 300
    implicitHeight: body.implicitHeight + 24
    padding: 12
    margins: 8
    popupType: T.Popup.Item
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    background: Rectangle {
        color: Theme.raised
        border.width: 1
        border.color: Theme.edge
    }
    onAboutToShow: {
        condition.text = desk.condition;
        offer();
    }
    onOpened: status.forceActiveFocus(Qt.TabFocusReason)
    function offer(): void {
        offered = condition.activeFocus ? desk.completions(condition.text.slice(0, condition.cursorPosition)) : {
            items: [],
            prefix: 0
        };
    }
    function take(word: string): void {
        const at = condition.cursorPosition;
        condition.remove(at - offered.prefix, at);
        condition.insert(at - offered.prefix, word);
        condition.forceActiveFocus(Qt.OtherFocusReason);
        desk.find(condition.text, false);
    }
    contentItem: Column {
        id: body
        spacing: 8
        FormField {
            width: parent.width
            label: qsTr("Status")
            USelect {
                id: status
                objectName: "status"
                width: parent.width
                model: [qsTr("Any"), qsTr("Online"), qsTr("Stale"), qsTr("Offline"), qsTr("Needs attention")]
                currentIndex: Math.max(0, box.statuses.indexOf(box.desk.status))
                Accessible.name: qsTr("Status")
                onActivated: at => box.desk.status = box.statuses[at]
            }
        }
        FormField {
            width: parent.width
            visible: box.desk.groups.length > 0
            label: qsTr("Group")
            USelect {
                objectName: "group"
                width: parent.width
                model: [qsTr("Any"), ...box.desk.groups]
                currentIndex: box.desk.groups.indexOf(box.desk.group) + 1
                Accessible.name: qsTr("Group")
                onActivated: at => box.desk.group = at > 0 ? box.desk.groups[at - 1] : ""
            }
        }
        FormField {
            width: parent.width
            visible: box.desk.tags.length > 0
            label: qsTr("Tag")
            USelect {
                objectName: "tag"
                width: parent.width
                model: [qsTr("Any"), ...box.desk.tags]
                currentIndex: box.desk.tags.indexOf(box.desk.tag) + 1
                Accessible.name: qsTr("Tag")
                onActivated: at => box.desk.tag = at > 0 ? box.desk.tags[at - 1] : ""
            }
        }
        FormField {
            visible: box.desk.categories.length > 0
            width: parent.width
            label: qsTr("Category")
            Row {
                width: parent.width
                spacing: 8
                USelect {
                    id: category
                    objectName: "category"
                    readonly property var one: box.desk.categories[currentIndex] ?? {
                        id: "",
                        values: []
                    }
                    width: (parent.width - 8) / 2
                    model: box.desk.categories.map(c => c.name)
                    Accessible.name: qsTr("Category")
                }
                USelect {
                    objectName: "categoryValue"
                    width: (parent.width - 8) / 2
                    model: category.one.values.map(v => v.text)
                    currentIndex: Math.max(0, category.one.values.findIndex(v => v.tag === (box.desk.values[category.one.id] ?? "")))
                    Accessible.name: qsTr("Value")
                    onActivated: at => box.desk.setValue(category.one.id, category.one.values[at].tag)
                }
            }
        }
        FormField {
            visible: box.desk.smartGroups.length > 0
            width: parent.width
            label: qsTr("Smart group")
            USelect {
                objectName: "smartGroup"
                width: parent.width
                model: [qsTr("Any"), ...box.desk.smartGroups.map(g => g.name)]
                currentIndex: box.desk.smartGroups.findIndex(g => g.id === box.desk.smartGroup) + 1
                Accessible.name: qsTr("Smart group")
                onActivated: at => box.desk.smartGroup = at > 0 ? box.desk.smartGroups[at - 1].id : ""
            }
        }
        FormField {
            width: parent.width
            label: qsTr("Condition")
            problem: box.desk.wrong ? box.desk.found : ""
            hint: box.desk.found !== "" ? box.desk.found : qsTr("As in a rule, such as disk.free < 10 GB")
            UField {
                id: condition
                objectName: "condition"
                width: parent.width
                font.family: Theme.mono
                wrong: box.desk.wrong
                Accessible.name: qsTr("Condition")
                Accessible.description: box.desk.found
                onTextEdited: {
                    box.desk.find(text, false);
                    box.offer();
                }
                onCursorPositionChanged: box.offer()
                onAccepted: {
                    box.desk.find(text, true);
                    box.close();
                }
            }
        }
        Flow {
            width: parent.width
            spacing: 4
            Repeater {
                model: box.offered.items.slice(0, 8)
                UChip {
                    required property string modelData
                    text: modelData
                    glyph: UIcon.None
                    hint: qsTr("Insert")
                    focusPolicy: Qt.TabFocus
                    onClicked: box.take(modelData)
                }
            }
        }
        Item {
            width: parent.width
            height: clear.height
            UButton {
                id: clear
                objectName: "clearFilters"
                kind: "quiet"
                x: -7
                text: qsTr("Clear filters")
                enabled: box.desk.filters.length > 0
                onClicked: {
                    box.desk.clearFilters();
                    condition.text = "";
                }
            }
            UButton {
                objectName: "closeFilters"
                anchors.right: parent.right
                text: qsTr("Done")
                onClicked: box.close()
            }
        }
    }
}
