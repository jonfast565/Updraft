import QtQuick

// The frame of every window: where (sidebar), which one (list), what about it (detail). The edges between them can be pulled.
Item {
    id: space
    property alias sidebar: places.data
    property alias list: middle.data
    property alias detail: page.data
    property bool listShown: true
    property bool listFills: false     // it is a table: it takes the room the detail leaves
    property bool detailShown: true
    property int narrowBelow: 760
    readonly property bool cramped: width < narrowBelow   // no room for names in the sidebar
    readonly property bool narrow: cramped || sideEdge.folded
    readonly property real room: width - side.width
    Rectangle {
        id: side
        width: space.narrow ? sideEdge.foldedTo : sideEdge.size
        height: parent.height
        color: Theme.ground
        Item {
            id: places
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                bottom: foot.top
            }
        }
        SidebarFoot {
            id: foot
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            narrow: space.narrow
            folds: !space.cramped
            onFoldAsked: {
                PaneSizes.fold(sideEdge.keptAs, !sideEdge.folded);
                PaneSizes.save();
            }
        }
        Rectangle {
            z: 1
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: Theme.line
        }
    }
    Rectangle {
        id: middle
        visible: space.listShown
        anchors.left: side.right
        width: !space.listShown ? 0 : !space.listFills ? listEdge.size : space.room - (space.detailShown ? pageEdge.size : 0)
        height: parent.height
        color: Theme.panel
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: Theme.line
        }
    }
    Rectangle {
        id: page
        visible: space.detailShown
        anchors {
            left: middle.right
            right: parent.right
        }
        height: parent.height
        color: Theme.page
    }
    UGrip {
        id: sideEdge
        objectName: "sidebarEdge"
        visible: !space.cramped
        keptAs: "sidebar"
        about: qsTr("Width of the sidebar")
        at: side.width
        standard: 164
        least: 140
        most: Math.max(standard, Math.min(360, standard + space.width - space.narrowBelow))
        foldBelow: 100
        foldedTo: 44
    }
    UGrip {
        id: listEdge
        objectName: "listEdge"
        visible: space.listShown && !space.listFills
        keptAs: "list"
        about: qsTr("Width of the list")
        at: side.width + middle.width
        standard: Math.max(240, Math.min(320, space.width * 0.28))
        least: 200
        most: Math.max(standard, space.room - 320)
    }
    UGrip {
        id: pageEdge
        objectName: "detailEdge"
        visible: space.listShown && space.listFills && space.detailShown
        keptAs: "detail"
        about: qsTr("Width of the details")
        at: side.width + middle.width
        after: true
        standard: Math.max(380, Math.min(520, space.room * 0.42))
        least: 300
        most: Math.max(standard, space.room - 240)
    }
    UWaiting {
        objectName: "working"
        z: 6
        width: parent.width
        on: Activity.on
        name: qsTr("Working")
    }
}
