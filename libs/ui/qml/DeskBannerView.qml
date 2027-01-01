import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// One look in light and dark: it must be told apart from every window under it.
Window {
    id: view
    required property DeskBanner banner
    // Using the mouse pauses a macro, perhaps on the way to End: what then appears under the pointer must not continue it.
    property double since: 0
    property int still: 700
    Connections {
        target: view.banner
        property bool was: false
        function onChanged() {
            if (view.banner.paused && !was) {
                view.since = Date.now();
            }
            was = view.banner.paused;
        }
    }
    title: qsTr("Screen sharing")
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    width: row.implicitWidth + 26
    height: Math.max(48, words.height + 20)
    onClosing: close => {
        close.accepted = false;
        banner.endRequested();
    }

    component Answer: T.Button {
        id: answer
        implicitWidth: label.implicitWidth + 28
        implicitHeight: 32
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        Accessible.name: text
        contentItem: UText {
            id: label
            text: answer.text
            color: "#7a1a12"
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.NoWrap
        }
        background: Rectangle {
            color: answer.hovered ? "#ffe9e6" : "white"
        }
    }
    Rectangle {
        anchors.fill: parent
        color: "#b42318"
        border {
            width: 1
            color: "#7a1a12"
        }
        MouseArea {   // it can be moved off what it covers
            anchors.fill: parent
            onPressed: view.banner.grab()
            onPositionChanged: view.banner.drag()
        }
        Row {
            id: row
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            UText {
                id: words
                objectName: "text"
                width: Math.min(implicitWidth, view.banner.room)
                text: view.banner.text
                color: "white"
                anchors.verticalCenter: parent.verticalCenter
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            UText {
                objectName: "code"
                visible: text !== ""
                text: view.banner.code
                color: "white"
                font.weight: Font.DemiBold
                wrapMode: Text.NoWrap
                anchors.verticalCenter: parent.verticalCenter
                Accessible.role: Accessible.StaticText
                Accessible.name: text
                Accessible.description: qsTr("The person connecting sees the same code. If it differs, press End.")
            }
            UText {
                objectName: "clock"
                visible: text !== ""
                text: view.banner.clock
                color: "white"
                wrapMode: Text.NoWrap
                anchors.verticalCenter: parent.verticalCenter
            }
            Answer {
                objectName: "continue"
                anchors.verticalCenter: parent.verticalCenter
                visible: view.banner.paused
                text: qsTr("Continue")
                Accessible.name: qsTr("Continue the macro")
                onClicked: {
                    if (Date.now() - view.since > view.still) {
                        view.banner.continueRequested();
                    }
                }
            }
            Answer {
                objectName: "microphoneOff"
                anchors.verticalCenter: parent.verticalCenter
                visible: view.banner.microphone
                text: qsTr("Turn off microphone")
                onClicked: view.banner.microphoneOffRequested()
            }
            Answer {
                objectName: "end"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("End")
                onClicked: view.banner.endRequested()
            }
        }
    }
}
