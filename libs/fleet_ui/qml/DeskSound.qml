import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// One line of sound: a click turns it on or off, and the arrow opens its volume and devices.
Row {
    id: sound
    required property SoundLineModel line
    signal pictureWanted
    spacing: -1
    UButton {
        objectName: "toggle"
        glyph: sound.line.microphone ? (sound.line.on && !sound.line.muted ? UIcon.Microphone : UIcon.MicrophoneOff) : (sound.line.on && !sound.line.muted ? UIcon.Speaker : UIcon.SpeakerOff)
        text: sound.line.text
        tip: sound.line.act
        enabled: sound.line.whyNot === ""
        why: sound.line.whyNot
        onClicked: {
            sound.line.toggle();
            sound.pictureWanted();
        }
    }
    UButton {
        id: more
        objectName: "more"
        glyph: UIcon.Down
        tip: qsTr("%1: volume and devices").arg(sound.line.name)
        enabled: sound.line.whyNot === ""
        why: sound.line.whyNot
        onClicked: panel.visible ? panel.close() : panel.open()
        T.Popup {
            id: panel
            objectName: "panel"
            y: more.height + 4
            x: more.width - width
            width: 300
            implicitHeight: contentItem.implicitHeight + 2 * padding
            margins: 8
            padding: 12
            popupType: T.Popup.Item
            onAboutToShow: sound.line.look()
            closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
            contentItem: Column {
                spacing: 8
                UText {
                    text: qsTr("Volume")
                    font.weight: Font.DemiBold
                }
                USlider {
                    objectName: "volume"
                    width: parent.width
                    name: qsTr("Volume")
                    from: 0
                    to: 2
                    stepSize: 0.05
                    value: sound.line.volume
                    onWanted: value => sound.line.volume = value
                }
                Rectangle {   // what comes, now
                    width: parent.width - 52
                    height: 4
                    color: Theme.line
                    Accessible.role: Accessible.Indicator
                    Accessible.name: qsTr("How loud it is now")
                    Rectangle {
                        width: parent.width * Math.min(1, sound.line.level)
                        height: parent.height
                        color: Theme.accent
                    }
                }
                UCheck {
                    objectName: "mute"
                    text: qsTr("Mute")
                    enabled: sound.line.on
                    on: sound.line.muted
                    onClicked: sound.line.toggleMute()
                }
                UText {
                    text: sound.line.hereName
                    font.weight: Font.DemiBold
                }
                USelect {
                    objectName: "here"
                    width: parent.width
                    model: sound.line.here
                    currentIndex: sound.line.hereAt
                    Accessible.name: sound.line.hereName
                    onActivated: index => sound.line.chooseHere(index)
                }
                UText {
                    visible: sound.line.there.length > 0
                    text: sound.line.thereName
                    font.weight: Font.DemiBold
                }
                USelect {
                    objectName: "there"
                    visible: sound.line.there.length > 0
                    width: parent.width
                    model: sound.line.there
                    currentIndex: sound.line.thereAt
                    Accessible.name: sound.line.thereName
                    onActivated: index => sound.line.chooseThere(index)
                }
            }
            background: Rectangle {
                color: Theme.raised
                border.width: 1
                border.color: Theme.edge
            }
        }
    }
}
