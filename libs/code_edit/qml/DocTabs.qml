pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The open scripts, side by side over everything that belongs to the one in front. Too many for the window: they scroll.
Item {
    id: strip
    required property OpenDocuments docs
    implicitHeight: 30
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Open scripts")
    Rectangle {
        anchors.fill: parent
        color: Theme.panel
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }
    readonly property bool mac: Qt.platform.os === "osx"
    Shortcut {
        sequences: strip.mac ? ["Ctrl+}", "Meta+Tab"] : ["Ctrl+Tab", "Ctrl+PgDown"]
        onActivated: strip.docs.step(1)
    }
    Shortcut {
        sequences: strip.mac ? ["Ctrl+{", "Meta+Shift+Tab"] : ["Ctrl+Shift+Tab", "Ctrl+PgUp"]
        onActivated: strip.docs.step(-1)
    }
    ListView {
        id: row
        width: Math.min(contentWidth, strip.width - fresh.width)
        height: parent.height
        orientation: ListView.Horizontal
        clip: true
        interactive: contentWidth > width
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        cacheBuffer: 4000                    // all of them, for their widths
        model: strip.docs
        currentIndex: strip.docs.current
        highlightFollowsCurrentItem: false
        onCurrentIndexChanged: Qt.callLater(reveal)
        onCountChanged: Qt.callLater(reveal)
        onWidthChanged: Qt.callLater(reveal)
        function reveal(): void {
            if (currentIndex >= 0) {
                positionViewAtIndex(currentIndex, ListView.Contain);
            }
        }
        delegate: T.AbstractButton {
            id: tab
            required property int index
            required property string title
            required property bool edited
            required property string place
            objectName: "tab" + index
            text: title
            checked: index === strip.docs.current
            width: Math.min(220, words.implicitWidth + 44)
            height: strip.height
            leftPadding: 10
            focusPolicy: Qt.TabFocus
            hoverEnabled: true
            onClicked: strip.docs.choose(index)
            Keys.onReturnPressed: strip.docs.choose(index)
            Keys.onEnterPressed: strip.docs.choose(index)
            Accessible.role: Accessible.PageTab
            Accessible.name: edited ? qsTr("%1, edited").arg(title) : title
            Accessible.selected: checked
            Accessible.onPressAction: strip.docs.choose(index)
            contentItem: Item {
                UText {
                    id: words
                    width: tab.width - 44
                    anchors.verticalCenter: parent.verticalCenter
                    text: tab.text
                    wrapMode: Text.NoWrap
                    elide: Text.ElideMiddle
                    font.weight: tab.checked ? Font.DemiBold : Font.Normal
                    color: tab.checked ? Theme.ink : Theme.muted
                }
            }
            background: Rectangle {
                color: tab.checked ? Theme.page : tab.hovered ? Theme.hover : "transparent"
                Rectangle {
                    visible: tab.checked
                    width: parent.width
                    height: 2
                    color: Theme.accent
                }
                Rectangle {
                    visible: !tab.checked
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Rectangle {
                    anchors.right: parent.right
                    width: 1
                    height: parent.height
                    color: Theme.line
                }
                UFocus {
                    anchors.margins: 0
                    shown: tab.visualFocus
                }
            }
            TapHandler {
                acceptedButtons: Qt.MiddleButton
                onTapped: strip.docs.close(tab.index)
            }
            UIconButton {                    // unsaved: a square in place of the cross, until the pointer comes
                id: shut
                objectName: "closeTab" + tab.index
                anchors {
                    right: parent.right
                    rightMargin: 5
                    verticalCenter: parent.verticalCenter
                }
                width: 22
                height: 22
                focusPolicy: Qt.NoFocus      // Ctrl+W does it
                text: qsTr("Close %1").arg(tab.title)
                glyph: tab.edited && !tab.hovered && !hovered ? UIcon.None : UIcon.Cancel
                onClicked: strip.docs.close(tab.index)
                Rectangle {
                    objectName: "unsaved" + tab.index
                    visible: shut.glyph === UIcon.None
                    anchors.centerIn: parent
                    width: 7
                    height: 7
                    color: Theme.ink
                }
            }
            UTip {
                shown: tab.hovered && !shut.hovered && tab.place !== ""
                text: tab.place
            }
        }
    }
    UIconButton {
        id: fresh
        objectName: "newTab"
        anchors.left: row.right
        anchors.verticalCenter: parent.verticalCenter
        glyph: UIcon.Add
        text: qsTr("New script")
        onClicked: strip.docs.startNew()
    }
}
