pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Forms

// Network installation: the machines, and for the chosen one what it gets and the installer's answer file.
Column {
    id: fields
    required property BootProfilesForm form
    property real scrolled
    property real room: 400
    readonly property bool some: form.record !== ""
    spacing: 8
    UChoice {
        objectName: "netbootMode"
        name: qsTr("What to send")
        options: [qsTr("Install machines"), qsTr("Clear all profiles")]
        current: fields.form.clearing ? 1 : 0
        onPicked: index => fields.form.clearing = index === 1
    }
    UText {
        objectName: "clearing"
        visible: fields.form.clearing
        width: parent.width
        text: qsTr("The boot server installs no more machines.")
    }
    Row {
        id: both
        visible: !fields.form.clearing
        width: parent.width
        spacing: 16
        RecordList {
            id: side
            width: 200
            scrolled: fields.scrolled - both.y
            room: fields.room
            form: fields.form
        }
        Column {
            id: one
            readonly property real half: (width - 12) / 2
            visible: fields.some
            width: parent.width - side.width - 16
            spacing: 8
            Row {
                width: parent.width
                spacing: 12
                RecordField {
                    width: one.half
                    form: fields.form
                    of: "hostname"
                    holder: "lab01"
                }
                RecordField {
                    width: one.half
                    form: fields.form
                    of: "mac"
                    holder: "52:54:00:12:34:56"
                }
            }
            Row {
                width: parent.width
                spacing: 12
                RecordSelect {
                    width: one.half
                    form: fields.form
                    of: "kind"
                }
                RecordSelect {
                    width: one.half
                    form: fields.form
                    of: "arch"
                }
            }
            Row {
                width: parent.width
                spacing: 12
                RecordSelect {
                    width: one.half
                    form: fields.form
                    of: "hypervisor"
                }
                UCheck {
                    objectName: "guest_tools"
                    visible: fields.form.values["guest_tools"] !== undefined
                    y: parent.height - height
                    width: one.half
                    text: fields.form.labels["guest_tools"]
                    on: fields.form.values["guest_tools"] ?? false
                    onClicked: fields.form.set("guest_tools", !on)
                }
            }
            Item {
                width: parent.width
                height: aboutFiles.height
                UText {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Files on the boot server")
                    font.weight: Font.DemiBold
                }
                UInfo {
                    id: aboutFiles
                    anchors.right: parent.right
                    about: qsTr("the files")
                    words: qsTr("The files have to be in the boot server's downloads folder: send them there first with “Download a file”. The SHA-256 makes sure that nobody swapped one, and a file that differs isn't used. “Local copy…” works it out from the same file on this computer.")
                }
            }
            Repeater {
                model: fields.form.files
                BootFile {
                    required label
                    width: one.width
                    form: fields.form
                    hint: needed ? "" : qsTr("Optional")
                }
            }
            UButton {
                objectName: "addDriver"
                visible: fields.form.takesDrivers
                text: qsTr("Add a driver")
                onClicked: fields.form.addDriver()
            }
            Row {
                visible: fields.form.reading !== ""
                width: parent.width
                spacing: 8
                UBar {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - stop.width - 8
                    name: qsTr("Reading: %1").arg(fields.form.reading)
                    value: fields.form.progress
                }
                UButton {
                    id: stop
                    objectName: "stopReading"
                    text: qsTr("Stop")
                    Accessible.name: qsTr("Stop reading the local copy")
                    onClicked: fields.form.stopReading()
                }
            }
            RecordField {
                width: parent.width
                form: fields.form
                of: "cmdline"
                holder: qsTr("None")
            }
            FormField {
                width: parent.width
                label: fields.form.labels["config"]
                problem: fields.form.problems["config"] ?? ""
                Column {
                    width: parent.width
                    spacing: 4
                    Rectangle {
                        id: box
                        readonly property real place: one.height > 0 && fields.scrolled > -1e6 ? mapToItem(fields, 0, 0).y : 0
                        width: parent.width
                        height: 168
                        color: "transparent"
                        // Qt's software renderer draws the text unclipped once all of it is scrolled out.
                        opacity: place < fields.scrolled + fields.room && place + height > fields.scrolled ? 1 : 0
                        Flickable {
                            id: page
                            anchors.fill: parent
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            T.ScrollBar.vertical: UScroll {}
                            T.TextArea.flickable: UArea {
                                id: answer
                                objectName: "config"
                                text: fields.form.values["config"] ?? ""
                                font.family: Theme.mono
                                font.pixelSize: Theme.small
                                wrong: (fields.form.problems["config"] ?? "") !== ""
                                Accessible.name: fields.form.labels["config"]
                                onTextChanged: {
                                    if (activeFocus && text !== fields.form.values["config"]) {
                                        fields.form.set("config", text);
                                    }
                                }
                            }
                        }
                    }
                    AnswerMarks {
                        document: answer.textDocument
                        words: fields.form.unknownWords
                        color: Theme.tones[4]
                    }
                    UText {
                        objectName: "answerNote"
                        width: parent.width
                        visible: text !== ""
                        text: fields.form.answerNote
                        color: Theme.tones[4]
                        font.pixelSize: Theme.small
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                    Row {
                        spacing: 8
                        UButton {
                            objectName: "example"
                            text: qsTr("Fill in an example")
                            enabled: fields.form.whyNoExample === ""
                            onClicked: fields.form.example()
                        }
                        USelect {
                            objectName: "placeholder"
                            width: 150
                            popup.width: 340
                            model: fields.form.placeholders.map(p => qsTr("%1  %2").arg(p.word).arg(p.about))
                            currentIndex: -1
                            displayText: qsTr("Insert")
                            Accessible.name: qsTr("Insert a placeholder")
                            onActivated: index => {
                                const word = fields.form.placeholders[index].word;
                                currentIndex = -1;
                                answer.forceActiveFocus();
                                answer.insert(answer.cursorPosition, word);
                            }
                        }
                        UText {
                            objectName: "whyNoExample"
                            anchors.verticalCenter: parent.verticalCenter
                            visible: text !== ""
                            text: fields.form.whyNoExample
                            color: Theme.muted
                            font.pixelSize: Theme.small
                        }
                    }
                }
            }
        }
    }
}
