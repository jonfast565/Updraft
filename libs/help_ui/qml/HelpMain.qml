pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Updraft's own help window: the contents or what a search found, and the article.
T.ApplicationWindow {
    id: win
    required property HelpDesk desk
    title: qsTr("%1 – Updraft Help").arg(desk.title)
    width: 860
    height: 640
    minimumWidth: 560
    minimumHeight: 380
    color: Theme.page
    font.pixelSize: Theme.body
    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: {
            seek.forceActiveFocus(Qt.ShortcutFocusReason);
            seek.selectAll();
        }
    }
    Shortcut {
        sequences: [StandardKey.Back]
        onActivated: win.desk.back()
    }
    Shortcut {
        sequences: [StandardKey.Forward]
        onActivated: win.desk.forward()
    }
    Shortcut {
        sequences: [StandardKey.Close]
        onActivated: win.close()
    }
    Connections {
        target: win.desk
        function onTopicChanged(): void {
            page.contentY = 0;
        }
    }

    Rectangle {
        id: side
        width: edge.size
        height: parent.height
        color: Theme.ground
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: Theme.line
        }
        UField {
            id: seek
            objectName: "helpSearch"
            x: Theme.pad
            y: (Theme.header - height) / 2
            width: parent.width - 2 * x
            placeholderText: qsTr("Search")
            text: win.desk.search
            Accessible.name: qsTr("Search the help")
            onTextEdited: win.desk.search = text
            Keys.onDownPressed: topics.forceActiveFocus(Qt.TabFocusReason)
            Keys.onReturnPressed: topics.go(0)
            Keys.onEscapePressed: win.desk.search = ""
        }
        SidebarFoot {
            id: version
            folds: false
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
        }
        UList {
            id: topics
            objectName: "topics"
            anchors {
                left: parent.left
                right: parent.right
                rightMargin: 1
                top: parent.top
                topMargin: Theme.header
                bottom: version.top
            }
            name: qsTr("Articles")
            model: win.desk.topics
            chosen: win.desk.topic
            onPicked: key => win.desk.open(key)
            section.property: "group"
            section.delegate: GroupHeading {
                required property string section
                visible: section !== ""
                height: visible ? implicitHeight : 0
                text: section
            }
            delegate: UListRow {
                required text
                required line
                objectName: "topic-" + key
                selected: key === (ListView.view as UList)?.chosen
            }
        }
        UEmpty {
            objectName: "nothingFound"
            anchors.fill: topics
            visible: win.desk.topics.count === 0
            glyph: UIcon.Search
            title: qsTr("Nothing found")
            text: qsTr("Try fewer or other words.")
            action: qsTr("Clear search")
            onTriggered: {
                win.desk.search = "";
                seek.forceActiveFocus(Qt.OtherFocusReason);
            }
        }
    }

    UGrip {
        id: edge
        objectName: "topicsEdge"
        keptAs: "help-topics"
        about: qsTr("Width of the articles")
        at: side.width
        standard: Math.max(220, Math.min(280, win.width * 0.3))
        least: 160
        most: Math.max(standard, win.width - 340)
    }

    Item {
        id: header
        anchors {
            left: side.right
            right: parent.right
        }
        height: Theme.header
        Row {
            id: ways
            x: 6
            anchors.verticalCenter: parent.verticalCenter
            UIconButton {
                objectName: "back"
                text: qsTr("Back")
                glyph: UIcon.Back
                enabled: win.desk.canGoBack
                onClicked: win.desk.back()
            }
            UIconButton {
                objectName: "forward"
                text: qsTr("Forward")
                glyph: UIcon.Forward
                enabled: win.desk.canGoForward
                onClicked: win.desk.forward()
            }
        }
        UText {
            objectName: "articleTitle"
            anchors {
                left: ways.right
                leftMargin: 6
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            text: win.desk.title
            font.pixelSize: Theme.title
            font.weight: Font.Bold
            elide: Text.ElideRight
            wrapMode: Text.NoWrap
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
        }
    }
    Flickable {
        id: page
        objectName: "articlePage"
        anchors {
            left: side.right
            right: parent.right
            top: header.bottom
            bottom: parent.bottom
        }
        clip: true
        contentHeight: all.height + 24
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: all
            x: 20
            y: 16
            width: Math.min(620, page.width - 2 * x)
            spacing: 14
            UArticle {
                id: article
                objectName: "article"
                width: parent.width
                markdown: win.desk.text
                onFollowed: link => win.desk.follow(link)
            }
            Column {
                width: parent.width
                visible: win.desk.related.count > 0
                GroupHeading {
                    leftPadding: 0
                    text: qsTr("See also")
                }
                Repeater {
                    model: win.desk.related
                    UListRow {
                        id: other
                        required text
                        objectName: "related-" + key
                        width: parent?.width ?? 0
                        focusPolicy: Qt.StrongFocus
                        ring: visualFocus
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        Accessible.role: Accessible.Link
                        onClicked: win.desk.open(key)
                        UFocus {
                            shown: other.visualFocus
                        }
                    }
                }
            }
        }
    }
}
