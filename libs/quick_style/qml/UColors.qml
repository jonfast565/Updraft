pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// The main colour and the gray of light and of dark mode, with a sample of each.
USheet {
    id: sheet
    objectName: "colors"
    width: Math.min(520, (T.Overlay.overlay?.width ?? 560) - 40)
    title: qsTr("Colors")
    verb: qsTr("Save")
    link: look.standard ? "" : qsTr("Standard colors")
    ready: look.ready
    onAboutToShow: look.begin()
    onLinked: look.reset()
    onAccepted: look.save()
    Look {
        id: look
    }

    component Choice: FormField {
        id: choice
        required property int slot
        problem: look.problems[slot]
        hint: look.hints[slot]
        Column {
            width: parent.width
            spacing: 5
            Row {
                spacing: 4
                Repeater {
                    model: look.choices(choice.slot)
                    T.AbstractButton {
                        id: swatch
                        required property string modelData
                        required property int index
                        readonly property bool on: look.texts[choice.slot].toLowerCase() === modelData
                        objectName: "swatch" + choice.slot + index
                        width: 22
                        height: 22
                        focusPolicy: Qt.StrongFocus
                        hoverEnabled: true
                        text: look.nameOf(choice.slot, index)
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: choice.label + ": " + text
                        Accessible.checked: on
                        onClicked: look.set(choice.slot, modelData)
                        background: Rectangle {
                            color: "transparent"
                            border.width: swatch.on ? 2 : 0
                            border.color: Theme.ink
                            Rectangle {
                                anchors {
                                    fill: parent
                                    margins: 4
                                }
                                color: swatch.modelData
                            }
                            UFocus {
                                shown: swatch.visualFocus
                            }
                        }
                        UTip {
                            shown: swatch.hovered
                            text: swatch.text
                        }
                    }
                }
            }
            Row {
                spacing: 6
                UField {
                    id: hex
                    objectName: "hex" + choice.slot
                    width: 90
                    maximumLength: 7
                    font.family: Theme.mono
                    wrong: choice.problem !== ""
                    text: look.texts[choice.slot]
                    Accessible.name: qsTr("%1, as #rrggbb").arg(choice.label)
                    onTextEdited: look.set(choice.slot, text)
                    Connections {
                        target: look
                        function onChanged(): void {
                            if (hex.text !== look.texts[choice.slot]) {
                                hex.text = look.texts[choice.slot];
                            }
                        }
                    }
                }
                UButton {
                    objectName: "pick" + choice.slot
                    text: qsTr("Pick…")
                    Accessible.name: qsTr("Pick: %1").arg(choice.label)
                    onClicked: look.pick(choice.slot)
                }
            }
        }
    }
    component Sample: Rectangle {
        id: sample
        required property shades tone
        height: 76
        color: tone.page
        border.width: 1
        border.color: tone.line
        clip: true
        Accessible.ignored: true
        Rectangle {
            x: 1
            y: 1
            width: 100
            height: parent.height - 2
            color: sample.tone.ground
            Rectangle {
                y: 8
                width: parent.width
                height: 24
                color: sample.tone.selected
                Rectangle {
                    width: 2
                    height: parent.height
                    color: sample.tone.accent
                }
            }
            UText {
                x: 12
                y: 11
                text: qsTr("Machines")
                color: sample.tone.ink
                font.weight: Font.DemiBold
            }
            UText {
                x: 12
                y: 39
                text: qsTr("Scripts")
                color: sample.tone.ink
            }
            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: sample.tone.line
            }
        }
        Column {
            x: 114
            y: 9
            spacing: 6
            Row {
                spacing: 8
                UText {
                    text: "Build Mac"
                    color: sample.tone.ink
                    font.weight: Font.DemiBold
                }
                UText {
                    text: qsTr("Just now")
                    color: sample.tone.muted
                }
            }
            Row {
                spacing: 6
                Rectangle {
                    width: send.width + 22
                    height: 26
                    color: sample.tone.accent
                    UText {
                        id: send
                        anchors.centerIn: parent
                        text: qsTr("Send…")
                        color: sample.tone.onAccent
                        font.weight: Font.DemiBold
                    }
                }
                Rectangle {
                    width: more.width + 22
                    height: 26
                    color: "transparent"
                    border.width: 1
                    border.color: sample.tone.edge
                    UText {
                        id: more
                        anchors.centerIn: parent
                        text: qsTr("Results")
                        color: sample.tone.ink
                    }
                }
            }
        }
    }
    component Mode: Column {
        id: mode
        required property string name
        required property int from
        required property shades tone
        width: parent?.width ?? 0
        spacing: 6
        UText {
            text: mode.name
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Row {
            width: parent.width
            spacing: 12
            Choice {
                width: 170
                slot: mode.from
                label: qsTr("Main color")
            }
            Choice {
                width: 170
                slot: mode.from + 1
                label: qsTr("Gray")
            }
        }
        Sample {
            width: parent.width
            tone: mode.tone
        }
    }
    Mode {
        name: qsTr("Light mode")
        from: 0
        tone: look.light
    }
    Mode {
        name: qsTr("Dark mode")
        from: 2
        tone: look.dark
    }
}
