import QtQuick
import Updraft.Style

// Names that are known already, to pick one instead of typing it.
USelect {
    id: known
    property string about
    signal picked(string name)
    visible: count > 0
    width: visible ? 26 : 0
    currentIndex: -1
    displayText: ""
    popup.width: 260
    popup.x: width - 260
    Accessible.name: qsTr("Known: %1").arg(about)
    onActivated: {
        picked(currentText);
        currentIndex = -1;
    }
}
