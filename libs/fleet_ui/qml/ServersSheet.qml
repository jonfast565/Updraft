pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// The fleet servers to sign in to: each with a name, its address and a light that says whether it can be reached.
USheet {
    id: sheet
    required property ServersDesk desk
    objectName: "serversSheet"
    title: !desk.editing ? qsTr("Fleet servers") : desk.adding ? qsTr("Add a server") : qsTr("Change this server")
    verb: desk.editing ? qsTr("Save") : qsTr("Sign in…")
    ready: desk.editing ? desk.canSave : desk.whyNotSignIn === ""
    why: desk.editing ? "" : desk.whyNotSignIn
    stays: true
    backs: desk.editing
    first: list
    function go(): void {
        if (!ready) {
            return;
        }
        if (desk.editing) {
            desk.save();
        } else {
            desk.signIn();
        }
    }
    onSubmitted: go()
    onBack: desk.back()
    onClosed: desk.close()
    Connections {
        target: sheet.desk
        function onWanted(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
        function onEditingChanged(): void {
            address.text = sheet.desk.address;
            naming.text = sheet.desk.name;
            if (sheet.opened) {
                (sheet.desk.editing ? naming : list).forceActiveFocus(Qt.TabFocusReason);
            }
        }
    }

    Rectangle {
        visible: !sheet.desk.editing
        width: parent.width
        height: Theme.row * Math.max(2, Math.min(6, list.count)) + 2
        color: "transparent"
        border.width: 1
        border.color: list.activeFocus ? Theme.accent : Theme.line
        UList {
            id: list
            objectName: "serverList"
            anchors {
                fill: parent
                margins: 1
            }
            bottomMargin: 0
            name: qsTr("Fleet servers")
            model: sheet.desk.servers
            chosen: sheet.desk.chosen
            onPicked: key => sheet.desk.chosen = key
            Keys.onReturnPressed: sheet.go()
            Keys.onEnterPressed: sheet.go()
            delegate: UListRow {
                id: row
                required property string name
                required property string reach
                required line
                required property int index
                required property var model
                objectName: "server" + index
                text: name
                end: reach
                selected: key === sheet.desk.chosen
                onDoubleClicked: {
                    sheet.desk.chosen = key;
                    sheet.go();
                }
                lead: Rectangle {
                    objectName: "light"
                    width: 10
                    height: 10
                    color: Theme.tones[row.model.tone]
                }   // the word at the end says the same
            }
        }
        UText {
            objectName: "noServers"
            anchors.centerIn: parent
            visible: list.count === 0
            text: sheet.desk.looking ? qsTr("Looking on this network") : qsTr("No servers yet")
            color: Theme.muted
        }
    }
    UText {
        objectName: "lookingNearby"
        visible: !sheet.desk.editing && sheet.desk.looking && list.count > 0
        text: qsTr("Looking for others on this network")
        color: Theme.muted
        font.pixelSize: Theme.small
    }
    Row {
        visible: !sheet.desk.editing
        spacing: 8
        UButton {
            objectName: "addServer"
            text: qsTr("Add…")
            onClicked: sheet.desk.add()
        }
        UButton {
            objectName: "editServer"
            text: qsTr("Change…")
            enabled: sheet.desk.whyNotSignIn === ""
            why: sheet.desk.whyNotSignIn
            onClicked: sheet.desk.edit()
        }
        UButton {
            objectName: "removeServer"
            text: qsTr("Remove")
            enabled: sheet.desk.whyNotRemove === ""
            why: sheet.desk.whyNotRemove
            onClicked: sheet.desk.remove()
        }
    }
    FormField {
        width: parent.width
        visible: sheet.desk.editing
        label: qsTr("Name")
        problem: sheet.desk.nameProblem
        hint: qsTr("Empty: its address.")
        UField {
            id: naming
            objectName: "serverName"
            width: parent.width
            wrong: sheet.desk.nameProblem !== ""
            Accessible.name: qsTr("Name")
            onTextEdited: sheet.desk.name = text
            onAccepted: sheet.go()
        }
    }
    FormField {
        width: parent.width
        visible: sheet.desk.editing
        label: qsTr("Address")
        problem: sheet.desk.addressProblem
        UField {
            id: address
            objectName: "serverAddressField"
            width: parent.width
            placeholderText: "fleet.example.com"
            wrong: sheet.desk.addressProblem !== ""
            Accessible.name: qsTr("Address")
            onTextEdited: sheet.desk.address = text
            onAccepted: sheet.go()
        }
    }
}
