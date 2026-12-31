import QtQuick
import Updraft.Style

// What was found, how it is packaged, and where the result goes.
Column {
    id: form
    required property PackagerDesk desk
    function begin(): void {
        recipe.begin();
    }
    function holds(child: Item): bool {
        for (let at = child; at; at = at.parent) {
            if (at === form) {
                return true;
            }
        }
        return false;
    }
    padding: Theme.pad
    spacing: 10
    readonly property real room: width - 2 * padding
    Item {
        width: form.room
        height: Math.max(titles.height, other.height)
        Column {
            id: titles
            anchors {
                left: parent.left
                right: other.left
                rightMargin: 12
            }
            spacing: 2
            UText {
                objectName: "what"
                width: parent.width
                text: form.desk.what
                font.pixelSize: Theme.title
                font.weight: Font.Bold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            UText {
                objectName: "about"
                width: parent.width
                text: form.desk.about
                color: Theme.muted
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            }
        }
        UButton {
            id: other
            objectName: "startOver"
            anchors.right: parent.right
            text: qsTr("Start over")
            onClicked: form.desk.startOver()
        }
    }
    Item {
        visible: form.desk.notes !== ""
        width: form.room
        height: noticed.height
        UIcon {
            width: 16
            height: 16
            name: UIcon.Info
            color: Theme.muted
        }
        UText {
            id: noticed
            objectName: "noticed"
            x: 24
            width: parent.width - x
            text: form.desk.notes
        }
    }
    RecipeFields {
        id: recipe
        width: form.room
        model: form.desk.recipe
    }
    Rectangle {
        width: form.room
        height: 1
        color: Theme.line
    }
    OutputFields {
        width: form.room
        model: form.desk.output
    }
}
