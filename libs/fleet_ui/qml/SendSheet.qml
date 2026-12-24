pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// Sending a command: what, for whom, and a review.
USheet {
    id: sheet
    required property SendDesk desk
    readonly property int most: (T.Overlay.overlay?.height ?? 720) - 190
    objectName: "sendSheet"
    title: qsTr("Send")
    width: Math.min(600, (T.Overlay.overlay?.width ?? 640) - 40)
    stays: true
    backs: desk.step > SendDesk.What
    verb: desk.verb
    ready: desk.whyNot === ""
    why: desk.whyNot
    onSubmitted: desk.next()
    onBack: desk.back()
    onClosed: desk.close()
    Connections {
        target: sheet.desk
        function onAsked(): void { sheet.open(); }
        function onFinished(): void { sheet.close(); }
    }
    UChoice {
        objectName: "steps"
        name: qsTr("Steps")
        options: [qsTr("What"), qsTr("For"), qsTr("Review")]
        current: sheet.desk.step
        onPicked: index => sheet.desk.goTo(index)
    }
    Flickable {
        id: flick
        width: parent.width
        height: Math.min(contentHeight, sheet.most)
        contentHeight: pages.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: pages
            width: parent.width - 2
            Column {
                visible: sheet.desk.step === SendDesk.What
                width: parent.width
                spacing: 8
                FormField {
                    width: parent.width
                    label: qsTr("Action")
                    USelect {
                        objectName: "action"
                        width: parent.width
                        model: sheet.desk.actions.map(a => qsTr("%1: %2").arg(a.group).arg(a.text))
                        currentIndex: sheet.desk.actions.findIndex(a => a.key === sheet.desk.action)
                        Accessible.name: qsTr("Action")
                        onActivated: index => sheet.desk.action = sheet.desk.actions[index].key
                    }
                }
                Loader {
                    id: fields
                    width: parent.width
                    sourceComponent: sheet.desk.form instanceof PackagesForm ? packages : sheet.desk.form instanceof FetchForm ? fetch : sheet.desk.form instanceof CollectForm ? collect : plain
                }
                Component { id: plain; SendAction { form: sheet.desk.form as ActionForm } }
                Component { id: packages; SendPackages { form: sheet.desk.form as PackagesForm } }
                Component { id: fetch; SendFetch { form: sheet.desk.form as FetchForm } }
                Component { id: collect; SendCollect { form: sheet.desk.form as CollectForm } }
            }
            Column {
                visible: sheet.desk.step === SendDesk.For
                width: parent.width
                spacing: 8
                TargetPicker { width: parent.width; model: sheet.desk.target }
                SendReach { width: parent.width; desk: sheet.desk }
            }
            SendReview { visible: sheet.desk.step === SendDesk.Review; width: parent.width; desk: sheet.desk }
        }
    }
}
