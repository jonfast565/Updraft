import QtQuick
import Updraft.Fleet.Sessions

// The questions a session's window asks, and its closing.
Item {
    id: sheets
    required property SessionDesk desk
    signal closeWanted
    // Whether the window may go now; if not, the question comes up.
    function mayClose(): bool {
        if (desk.mayClose()) {
            return true;
        }
        desk.askToClose();
        return false;
    }
    Connections {
        target: sheets.desk
        function onCloseWanted(): void {
            sheets.closeWanted();
        }
    }
    SureSheet {
        desk: sheets.desk.sure
    }
    ApproveSheet {
        desk: sheets.desk.approving
    }
}
