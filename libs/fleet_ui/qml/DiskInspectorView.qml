pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Sessions

// The chosen file more closely: what is known about it, its text, its bytes, and a button to have it here.
Item {
    id: view
    required property DiskDesk desk
    readonly property DiskInspector file: desk.inspector
    readonly property bool filled: file.state === DiskInspector.Filled
    readonly property bool contents: file.view !== DiskInspector.Details
    FontMetrics {
        id: letters
        font.family: Theme.mono
        font.pixelSize: Theme.small
    }
    // "00000000  " before the bytes, three letters for each, one more as text
    readonly property int fits: Math.floor((width - 2 * Theme.pad - 12) / letters.averageCharacterWidth - 12) / 4
    Binding {
        target: view.file
        property: "across"
        value: view.fits >= 17 ? 16 : view.fits >= 8 ? 8 : 4
    }
    UHeader {
        id: head
        objectName: "inspected"
        width: parent.width
        text: view.file.name === "" ? qsTr("Nothing chosen") : view.file.name
    }
    UChoice {
        id: tabs
        objectName: "inspectAs"
        part: "inspect"
        anchors.top: head.bottom
        x: Theme.pad - 8
        beyond: x
        visible: view.file.name !== ""
        height: visible ? implicitHeight : 0
        name: qsTr("What to see of it")
        options: [qsTr("Details"), qsTr("Text"), qsTr("Hex")]
        current: view.file.view
        onPicked: index => view.file.view = index
    }
    Item {
        id: body
        anchors {
            top: tabs.bottom
            bottom: pages.top
            left: parent.left
            right: parent.right
        }
        Flickable {
            anchors.fill: parent
            visible: view.filled && !view.contents
            clip: true
            contentHeight: known.height
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: UScroll {}
            Column {
                id: known
                width: parent.width
                Repeater {
                    model: view.filled && !view.contents ? view.file.facts : []
                    UFact {
                        required property var modelData
                        name: modelData.name
                        value: modelData.value
                    }
                }
            }
        }
        Flickable {
            id: page
            objectName: "textPage"
            anchors.fill: parent
            visible: view.filled && view.file.view === DiskInspector.Text
            clip: true
            contentHeight: words.height + 16
            boundsBehavior: Flickable.StopAtBounds
            T.ScrollBar.vertical: UScroll {}
            USelectable {
                id: words
                objectName: "fileText"
                x: Theme.pad
                y: 8
                width: parent.width - 2 * x
                text: page.visible ? view.file.text : ""
                onTextChanged: page.contentY = 0
                wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
                font.family: Theme.mono
                font.pixelSize: Theme.small
                Accessible.name: qsTr("What is in the file")
            }
        }
        ListView {
            id: bytes
            objectName: "fileBytes"
            anchors {
                fill: parent
                leftMargin: Theme.pad
                topMargin: 8
            }
            visible: view.filled && view.file.view === DiskInspector.Bytes
            clip: true
            model: visible ? view.file.lines : []
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: true
            T.ScrollBar.vertical: UScroll {}
            Accessible.role: Accessible.List
            Accessible.name: qsTr("The bytes of the file, in hexadecimal")
            delegate: UText {
                required property string modelData
                text: modelData
                font.family: Theme.mono
                font.pixelSize: Theme.small
                wrapMode: Text.NoWrap
            }
        }
        UEmpty {
            objectName: "inspectEmpty"
            anchors.fill: parent
            visible: !view.filled
            glyph: view.file.state === DiskInspector.Failed ? UIcon.Alert : UIcon.Script
            title: ({
                    [DiskInspector.Nothing]: qsTr("Choose a file to look at it"),
                    [DiskInspector.Loading]: qsTr("Loading"),
                    [DiskInspector.Empty]: qsTr("An empty file"),
                    [DiskInspector.NoText]: qsTr("This isn’t text")
                })[view.file.state] ?? qsTr("Nothing to show")
            text: view.file.state === DiskInspector.Failed ? view.file.note : ""
            action: view.file.state === DiskInspector.NoText ? qsTr("Show it as hex") : ""
            onTriggered: view.file.view = DiskInspector.Bytes
        }
    }
    Item {
        id: pages
        anchors.bottom: foot.top
        width: parent.width
        height: visible ? Theme.header : 0
        visible: view.contents && view.file.parts
        UIconButton {
            id: back
            objectName: "partBefore"
            x: Theme.pad - 8
            anchors.verticalCenter: parent.verticalCenter
            glyph: UIcon.Back
            text: qsTr("The part before")
            enabled: view.file.before
            why: qsTr("This is the beginning.")
            onClicked: view.file.go(-1)
        }
        UText {
            id: section
            objectName: "part"
            anchors {
                left: back.right
                leftMargin: 4
                verticalCenter: parent.verticalCenter
            }
            text: view.file.where
            color: Theme.muted
            font.pixelSize: Theme.small
            wrapMode: Text.NoWrap
        }
        UIconButton {
            id: on
            objectName: "partAfter"
            anchors {
                left: section.right
                leftMargin: 4
                verticalCenter: parent.verticalCenter
            }
            glyph: UIcon.Forward
            text: qsTr("The next part")
            enabled: view.file.after
            why: qsTr("This is the end.")
            onClicked: view.file.go(1)
        }
        UField {
            id: place
            objectName: "partAt"
            readonly property string why: text === "" ? "" : view.file.whyNotAt(text)
            anchors {
                left: on.right
                leftMargin: 8
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            placeholderText: qsTr("Go to byte, such as 0x1000")
            wrong: why !== ""
            Accessible.name: qsTr("Go to byte")
            Accessible.description: why
            onAccepted: view.file.goTo(text)
        }
    }
    Column {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        spacing: 8
        bottomPadding: 10
        visible: view.file.name !== ""
        height: visible ? implicitHeight : 0
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        UText {
            objectName: "partWhy"
            x: Theme.pad
            width: parent.width - 2 * x
            visible: pages.visible && place.why !== ""
            text: place.why
            color: Theme.tones[5]
            font.pixelSize: Theme.small
        }
        UButton {
            objectName: "download"
            x: Theme.pad
            text: qsTr("Download…")
            enabled: view.desk.whyNotDownload === ""
            why: view.desk.whyNotDownload
            onClicked: view.desk.download()
        }
    }
}
