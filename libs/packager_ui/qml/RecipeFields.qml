pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// How it is packaged: only the fields that count for that kind of file, two side by side where there is room.
Column {
    id: fields
    required property RecipeModel model
    readonly property real cell: width >= 440 ? Math.floor((width - 10) / 2) : width
    function begin(): void {
        (model.version === "" && !model.fixed ? versionField : nameField).forceActiveFocus();
    }
    spacing: 8

    component Cell: FormField {
        required property int slot
        width: fields.cell
        problem: fields.model.problems[slot]
        hint: fields.model.hints[slot]
    }

    Item {
        visible: fields.model.lastTime !== ""
        width: parent.width
        height: Math.max(last.height, suggestion.height)
        UText {
            id: last
            objectName: "lastTime"
            anchors {
                left: parent.left
                right: suggestion.left
                rightMargin: 12
                verticalCenter: parent.verticalCenter
            }
            text: fields.model.lastTime
        }
        UButton {
            id: suggestion
            objectName: "suggestion"
            anchors.right: parent.right
            text: qsTr("Use the suggestion")
            onClicked: fields.model.useSuggestion()
        }
    }
    Flow {
        width: parent.width
        spacing: 10
        Cell {
            slot: RecipeModel.Name
            label: qsTr("Name")
            UField {
                id: nameField
                objectName: "name"
                width: parent.width
                enabled: !fields.model.fixed
                text: fields.model.name
                wrong: fields.model.problems[RecipeModel.Name] !== ""
                Accessible.name: qsTr("Name")
                onTextEdited: fields.model.name = text
            }
        }
        Cell {
            slot: RecipeModel.Product
            label: qsTr("ID")
            Row {
                width: parent.width
                spacing: 4
                UField {
                    objectName: "product"
                    width: parent.width - 32
                    enabled: !fields.model.fixed
                    text: fields.model.product
                    wrong: fields.model.problems[RecipeModel.Product] !== ""
                    Accessible.name: qsTr("ID")
                    onTextEdited: fields.model.product = text
                }
                UInfo {
                    about: qsTr("the ID")
                    article: "make-a-package"
                    words: qsTr("Machines tell products apart by it, such as acme-viewer. Keep it the same for every version: with another ID it is another product, and the old one isn't updated.")
                }
            }
        }
        Cell {
            slot: RecipeModel.Version
            label: qsTr("Version")
            UField {
                id: versionField
                objectName: "version"
                width: parent.width
                enabled: !fields.model.fixed
                text: fields.model.version
                wrong: fields.model.problems[RecipeModel.Version] !== ""
                Accessible.name: qsTr("Version")
                onTextEdited: fields.model.version = text
            }
        }
        Cell {
            slot: RecipeModel.System
            label: qsTr("System")
            USelect {
                objectName: "system"
                width: parent.width
                model: fields.model.systems
                currentIndex: fields.model.system
                Accessible.name: qsTr("System")
                onActivated: index => fields.model.system = index
            }
        }
        Cell {
            visible: fields.model.ways.length > 1
            slot: RecipeModel.Make
            label: qsTr("Make")
            USelect {
                objectName: "way"
                width: parent.width
                model: fields.model.ways
                currentIndex: fields.model.way
                Accessible.name: qsTr("Make")
                onActivated: index => fields.model.way = index
            }
        }
        Cell {
            visible: fields.model.takesPublisher
            slot: RecipeModel.Publisher
            label: qsTr("Publisher")
            UField {
                objectName: "publisher"
                width: parent.width
                text: fields.model.publisher
                wrong: fields.model.problems[RecipeModel.Publisher] !== ""
                Accessible.name: qsTr("Publisher")
                onTextEdited: fields.model.publisher = text
            }
        }
        Cell {
            visible: fields.model.takesFolder
            slot: RecipeModel.Folder
            label: qsTr("Install in")
            UField {
                objectName: "folder"
                width: parent.width
                text: fields.model.folder
                placeholderText: fields.model.usualFolder
                wrong: fields.model.problems[RecipeModel.Folder] !== ""
                Accessible.name: qsTr("Install in")
                onTextEdited: fields.model.folder = text
            }
        }
        FormField {
            visible: fields.model.takesSigning
            width: fields.cell
            label: qsTr("Signature")
            USelect {
                objectName: "signing"
                width: parent.width
                model: fields.model.signings
                currentIndex: fields.model.signing
                Accessible.name: qsTr("Signature")
                onActivated: index => fields.model.signing = index
            }
        }
        FormField {
            visible: fields.model.takesOpens
            width: fields.cell
            label: qsTr("People start")
            Row {
                width: parent.width
                spacing: 4
                USelect {
                    objectName: "opens"
                    width: parent.width - 32
                    model: fields.model.openable
                    currentIndex: fields.model.opens
                    Accessible.name: qsTr("People start")
                    onActivated: index => fields.model.opens = index
                }
                UInfo {
                    about: qsTr("what people start")
                    words: qsTr("The program people open. It gets a place in the Start menu, in Applications or in the menu of the desktop. If it has no window, it can be started by its name in a terminal instead.")
                }
            }
        }
        Cell {
            visible: fields.model.takesStart
            slot: RecipeModel.Start
            label: qsTr("Then run")
            Row {
                width: parent.width
                spacing: 4
                USelect {
                    objectName: "start"
                    width: parent.width - 32
                    model: fields.model.starts
                    currentIndex: fields.model.start
                    Accessible.name: qsTr("Then run")
                    onActivated: index => fields.model.start = index
                }
                UInfo {
                    about: qsTr("what runs")
                    words: qsTr("Runs once the files are in place, as the agent. If it ends with an error, the files are removed again.")
                }
            }
        }
        Cell {
            visible: fields.model.takesArguments
            slot: RecipeModel.Arguments
            label: qsTr("Arguments")
            Row {
                width: parent.width
                spacing: 4
                UField {
                    objectName: "arguments"
                    width: parent.width - 32
                    text: fields.model.arguments
                    wrong: fields.model.problems[RecipeModel.Arguments] !== ""
                    Accessible.name: qsTr("Arguments")
                    onTextEdited: fields.model.arguments = text
                }
                UInfo {
                    about: qsTr("arguments")
                    words: qsTr("Replaces the usual ones for this kind of installer. Put quotation marks around an argument with spaces.")
                }
            }
        }
    }
    Row {
        visible: fields.model.takesAttended
        spacing: 4
        UCheck {
            objectName: "attended"
            text: qsTr("Someone clicks through it")
            on: fields.model.attended
            onClicked: fields.model.attended = !fields.model.attended
        }
        UInfo {
            about: qsTr("attended installers")
            article: "make-a-package"
            words: qsTr("The agent fetches and checks it, then waits until the person at the machine starts it. For installers that can't run on their own.")
        }
    }
    UCheck {
        objectName: "offer"
        visible: fields.model.offerText !== ""
        text: fields.model.offerText
        on: fields.model.offer
        onClicked: fields.model.offer = !fields.model.offer
    }
}
