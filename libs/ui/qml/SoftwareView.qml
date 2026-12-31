pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Software
import Updraft.Style

// "Get software": what there is, and beside it (or in its place, in a small window) the package that is open.
Item {
    id: view
    required property AgentDesk desk
    readonly property SoftwareDesk software: desk.software
    readonly property bool beside: width >= 700
    function find(): void {
        software.close();
        browser.find();
    }

    UBanner {
        id: notice
        objectName: "softwareNotice"
        property string away                       // the one that was put away
        width: parent.width
        text: view.software.notice === away ? "" : view.software.notice
        tone: 4
        onDismissed: away = view.software.notice
    }
    SoftwareBrowser {
        id: browser
        objectName: "browser"
        anchors {
            left: parent.left
            right: parent.right
            rightMargin: view.software.open && view.beside ? page.width : 0
            top: notice.visible ? notice.bottom : parent.top
            bottom: together.visible ? together.top : parent.bottom
        }
        visible: !view.software.open || view.beside
        shelf: view.software.shelf
        title: qsTr("Get software")
        emptyTitle: qsTr("Nothing is offered yet")
        emptyText: qsTr("Your administrator chooses what shows here.")
        emptyAction: qsTr("Check again")
        failedText: view.desk.softwareOff
        onEmptyTriggered: view.software.check()
        onRetried: view.software.retry()
        onOpened: key => view.software.openPackage(key)
    }
    Item {   // for a collection
        id: together
        anchors {
            left: parent.left
            right: browser.right
            bottom: parent.bottom
        }
        visible: browser.visible && view.software.allText !== ""
        height: 44
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        UButton {
            objectName: "all"
            anchors {
                right: parent.right
                rightMargin: Theme.pad
                verticalCenter: parent.verticalCenter
            }
            text: view.software.allText
            onClicked: view.software.begin(SoftwareDesk.All)
        }
    }
    SoftwareDetail {
        id: page
        anchors {
            right: parent.right
            top: notice.visible ? notice.bottom : parent.top
            bottom: parent.bottom
        }
        width: view.beside ? edge.size : view.width
        visible: view.software.open
        beside: view.beside
        software: view.software
        onClosed: {
            view.software.close();
            browser.begin();
        }
        onVisibleChanged: {
            if (visible && !view.beside) {
                begin();
            }
        }
    }
    UGrip {
        id: edge
        objectName: "packageEdge"
        visible: view.beside && view.software.open
        after: true
        keptAs: "package"
        about: qsTr("Width of the package")
        at: page.x
        standard: Math.max(300, Math.min(420, view.width * 0.38))
        least: 260
        most: Math.max(standard, view.width - 300)
    }
    SoftwareQuestions {
        software: view.software
    }
}
