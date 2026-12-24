import QtQuick
import QtQuick.Templates as T

T.Menu {
    id: menu
    implicitWidth: Math.max(200, contentItem.implicitWidth + 12)
    implicitHeight: contentItem.implicitHeight + 12
    padding: 6
    margins: 8
    overlap: 1
    popupType: T.Popup.Item
    delegate: UMenuItem {}
    contentItem: ListView {
        implicitHeight: contentHeight
        implicitWidth: {
            let widest = 0;
            for (let i = 0; i < count; ++i) widest = Math.max(widest, menu.itemAt(i)?.implicitWidth ?? 0);
            return widest;
        }
        model: menu.contentModel
        interactive: false
        currentIndex: menu.currentIndex
    }
    background: Rectangle { radius: 10; color: Theme.raised; border.width: 1; border.color: Theme.edge }
}
