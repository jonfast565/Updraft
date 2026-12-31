pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

T.ApplicationWindow {
    id: win
    required property SetupWizard wizard
    title: wizard.title
    width: 560
    height: 380
    minimumWidth: 500
    minimumHeight: 330
    color: Theme.page
    font.pixelSize: Theme.body
    onClosing: close => close.accepted = wizard.mayClose()
    onActiveChanged: {
        if (active) {
            wizard.look();
        }
    }
    Connections {
        target: win.wizard
        function onCloseWanted(): void {
            win.close();
        }
    }
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }

    FocusScope {
        id: root
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: win.wizard.cancel()
        Keys.onReturnPressed: event => {
            if (!event.isAutoRepeat) {
                win.wizard.next();
            }
        }
        Keys.onEnterPressed: event => {
            if (!event.isAutoRepeat) {
                win.wizard.next();
            }
        }
        // To what is asked first, else to the button that goes on; without either, Escape still works.
        function begin(view: PageView): void {
            if (!view) {
                return;
            }
            const to = view.first ?? (forward.enabled ? forward : root);
            to.forceActiveFocus(Qt.OtherFocusReason);
        }

        SetupPicture {
            id: art
            objectName: "art"
            visible: win.wizard.hasArt
            width: visible ? 150 : 0
            height: parent.height
            wizard: win.wizard
            side: true
        }
        Item {
            id: header
            anchors {
                left: art.right
                right: parent.right
            }
            height: Math.max(52, said.height + 18)
            Rectangle {   // stands in for the publisher's icon
                id: tile
                x: Theme.pad
                anchors.verticalCenter: parent.verticalCenter
                width: 30
                height: 30
                color: "transparent"
                border.width: win.wizard.hasIcon ? 0 : 1
                border.color: Theme.accent
                UIcon {
                    visible: !win.wizard.hasIcon
                    anchors.centerIn: parent
                    width: 18
                    height: 18
                    name: UIcon.Package
                    color: Theme.accent
                }
                SetupPicture {
                    objectName: "icon"
                    visible: win.wizard.hasIcon
                    anchors.fill: parent
                    wizard: win.wizard
                }
            }
            Column {
                id: said
                anchors {
                    left: tile.right
                    leftMargin: 10
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                UText {
                    objectName: "pageTitle"
                    width: parent.width
                    text: win.wizard.heading
                    font.pixelSize: Theme.title
                    font.weight: Font.Bold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                UText {
                    objectName: "pageWords"
                    width: parent.width
                    visible: text !== ""
                    text: win.wizard.words
                    color: Theme.muted
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
        Item {
            anchors {
                left: art.right
                right: parent.right
                top: header.bottom
                bottom: foot.top
            }
            Repeater {
                model: win.wizard.pages
                Loader {
                    id: slot
                    required property int index
                    required property SetupPage modelData
                    anchors.fill: parent
                    active: index === win.wizard.index
                    sourceComponent: [welcome, license, folder, sections, script, progress, finish][modelData.kind]
                    onLoaded: Qt.callLater(root.begin, item as PageView)
                    Component {
                        id: welcome
                        WelcomeView {
                            page: slot.modelData as WelcomePage
                        }
                    }
                    Component {
                        id: license
                        LicenseView {
                            page: slot.modelData as LicensePage
                        }
                    }
                    Component {
                        id: folder
                        FolderView {
                            page: slot.modelData as FolderPage
                        }
                    }
                    Component {
                        id: sections
                        SectionsView {
                            page: slot.modelData as SectionsPage
                        }
                    }
                    Component {
                        id: script
                        ScriptView {
                            page: slot.modelData as ScriptPage
                            onAgain: win.wizard.next()
                        }
                    }
                    Component {
                        id: progress
                        ProgressView {
                            page: slot.modelData as ProgressPage
                            log: win.wizard.log
                        }
                    }
                    Component {
                        id: finish
                        FinishView {
                            page: slot.modelData as FinishPage
                            log: win.wizard.log
                        }
                    }
                }
            }
        }
        Item {
            id: foot
            anchors {
                left: art.right
                right: parent.right
                bottom: parent.bottom
            }
            height: 46
            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
            UText {
                objectName: "why"
                anchors {
                    left: parent.left
                    leftMargin: Theme.pad
                    right: buttons.left
                    rightMargin: 12
                    verticalCenter: parent.verticalCenter
                }
                text: win.wizard.why
                color: Theme.muted
                font.pixelSize: Theme.small
                maximumLineCount: 2
                elide: Text.ElideRight
                Accessible.name: text
            }
            UVersion {
                visible: win.wizard.why === ""
                anchors {
                    left: parent.left
                    leftMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
            }
            Row {
                id: buttons
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                    verticalCenter: parent.verticalCenter
                }
                spacing: 8
                UButton {
                    objectName: "cancel"
                    visible: !win.wizard.finished
                    enabled: win.wizard.canCancel
                    text: qsTranslate("QObject", "Cancel")
                    onClicked: win.wizard.cancel()
                }
                UButton {
                    objectName: "back"
                    visible: win.wizard.index > 0 && !win.wizard.finished && !win.wizard.running
                    enabled: win.wizard.canBack
                    text: qsTranslate("QObject", "< Back")
                    onClicked: win.wizard.back()
                }
                UButton {
                    id: forward
                    objectName: "next"
                    visible: !win.wizard.running
                    kind: "main"
                    text: win.wizard.verb
                    enabled: win.wizard.canNext
                    why: win.wizard.why
                    onClicked: win.wizard.next()
                }
            }
        }
    }
    AskSheets {
        wizard: win.wizard
    }
}
