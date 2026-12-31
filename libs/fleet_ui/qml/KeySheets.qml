pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// What the page Keys asks: who a new key is for, a new name, rights, and the main key.
Item {
    id: all
    required property KeysDesk desk
    readonly property ApproversDesk approvers: desk.approvers
    Connections {
        target: all.desk
        function onEmptied(): void {
            for (const open of [making, renaming, rights, root]) {
                open.close();
            }
        }
    }
    Connections {
        target: all.approvers
        function onNewNameAsked(): void {
            renaming.open();
        }
    }
    NewKeySheet {
        id: making
        form: all.desk.fresh
    }
    GitHubTokenSheet {
        form: all.desk.github
    }
    USheet {
        id: renaming
        objectName: "serverNameSheet"
        title: all.approvers.newNameTitle
        words: qsTr("For a key that was stolen. The server makes a new one, which waits to be granted in place of the old account.")
        verb: qsTr("Replace")
        ready: all.approvers.newNameProblem === ""
        first: fresh
        onAccepted: all.approvers.replaceServer()
        FormField {
            width: parent.width
            label: qsTr("Name of the new account")
            problem: all.approvers.newNameProblem
            UField {
                id: fresh
                objectName: "serverName"
                width: parent.width
                text: all.approvers.newName
                wrong: all.approvers.newNameProblem !== ""
                Accessible.name: qsTr("Name of the new account")
                onTextEdited: all.approvers.newName = text
                onAccepted: {
                    if (renaming.ready) {
                        renaming.accept();
                    }
                }
            }
        }
    }
    RightsSheet {
        id: rights
        form: all.approvers.rights
    }
    RootKeySheet {
        id: root
        form: all.approvers.root
    }
}
