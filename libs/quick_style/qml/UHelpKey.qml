import QtQuick

// The key for help, in every window: F1, and on a Mac its own as well.
Shortcut {
    id: key
    property string where    // where somebody is, as help::HelpPages has it
    signal asked             // for a window that finds that out only then
    sequences: Qt.platform.os === "osx" ? ["F1", "Ctrl+?"] : ["F1"]   // named: twice the same key would be neither
    context: Qt.WindowShortcut
    enabled: HelpDoor.there
    onActivated: {
        if (where === "") {
            asked();
        } else {
            HelpDoor.open(where);
        }
    }
}
