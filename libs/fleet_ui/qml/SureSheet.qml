import QtQuick
import Updraft.Style
import Updraft.Fleet.Sessions

USheet {
    id: sheet
    required property SureDesk desk
    property bool here: true   // the window it is in is the one that is used
    objectName: "sureSheet"
    title: desk.title
    words: desk.words
    verb: desk.verb
    danger: true
    onAccepted: desk.yes()
    onRejected: desk.close()
    Connections {
        target: sheet.desk
        function onAsked(): void {
            if (sheet.here) {
                sheet.open();
            }
        }
        function onTakenBack(): void {
            sheet.close();
        }
    }
}
