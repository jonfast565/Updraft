import QtQuick
import Updraft.Style

USheet {
    id: sheet
    required property SureDesk desk
    objectName: "sureSheet"
    title: desk.title
    words: desk.words
    verb: desk.verb
    danger: true
    onAccepted: desk.yes()
    onRejected: desk.close()
    Connections { target: sheet.desk; function onAsked(): void { sheet.open(); } }
}
