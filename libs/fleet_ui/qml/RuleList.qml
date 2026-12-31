pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The compliance rules, each with the share of machines that pass it.
Item {
    id: side
    required property ComplianceDesk desk
    function find(): bool {
        if (!search.visible) {
            return false;
        }
        search.forceActiveFocus(Qt.ShortcutFocusReason);
        search.selectAll();
        return true;
    }
    Item {
        id: header
        width: parent.width
        height: Theme.header
        UText {
            x: Theme.pad
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Compliance")
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Row {
            anchors {
                right: parent.right
                rightMargin: 6
                verticalCenter: parent.verticalCenter
            }
            spacing: 2
            UButton {
                objectName: "addRule"
                text: qsTr("Add…")
                Accessible.name: qsTr("Add a rule")
                enabled: side.desk.whyNot === ""
                why: side.desk.whyNot
                onClicked: side.desk.add()
            }
            UIconButton {
                id: more
                objectName: "moreRules"
                text: qsTr("More about the rules")
                glyph: UIcon.More
                onClicked: menu.popup(more, 0, more.height)
            }
        }
        UMenu {
            id: menu
            objectName: "rulesMenu"
            UMenuItem {
                objectName: "importRules"
                text: qsTr("Import rules…")
                enabled: side.desk.whyNot === ""
                why: side.desk.whyNot
                onTriggered: side.desk.importRules()
            }
            UMenuItem {
                objectName: "exportRules"
                text: qsTr("Export rules…")
                onTriggered: side.desk.exportRules()
            }
            UMenuItem {
                objectName: "copyRules"
                text: qsTr("Copy rules as JSON")
                onTriggered: side.desk.copyRules()
            }
            UMenuItem {
                objectName: "exportResults"
                text: qsTr("Export results…")
                onTriggered: side.desk.exportResults()
            }
        }
    }
    UField {
        id: search
        objectName: "ruleSearch"
        anchors.top: header.bottom
        x: Theme.pad
        width: parent.width - 2 * x
        visible: side.desk.list.count > 0 || text !== ""
        placeholderText: qsTr("Search")
        text: side.desk.search
        Accessible.name: qsTr("Search the rules")
        onTextEdited: side.desk.search = text
        Keys.onDownPressed: rules.forceActiveFocus(Qt.TabFocusReason)
        Keys.onEscapePressed: side.desk.search = ""
    }
    UList {
        id: rules
        objectName: "rules"
        anchors {
            left: parent.left
            right: parent.right
            top: search.bottom
            topMargin: 8
            bottom: parent.bottom
        }
        name: qsTr("Rules")
        model: side.desk.list
        chosen: side.desk.chosen
        onPicked: key => side.desk.chosen = key
        delegate: UListRow {
            required text
            required line
            required tone
            required property string rate
            objectName: "row-" + key
            end: rate
            selected: key === (ListView.view as UList)?.chosen
        }
        Rectangle {
            width: parent.width
            height: 1
            visible: search.visible
            color: Theme.line
        }
    }
}
