import QtQuick
import Updraft.Style

// Allowing machines to fail a rule for a while.
USheet {
    id: sheet
    required property ExceptionForm form
    objectName: "exceptionSheet"
    title: qsTr("Exception from “%1”").arg(form.rule)
    words: qsTr("For: %1").arg(form.whom)
    stays: true
    verb: qsTr("Allow")
    ready: form.whyNot === ""
    why: form.whyNot
    first: reason
    onSubmitted: form.save()
    onClosed: form.close()
    Connections {
        target: sheet.form
        function onAsked(): void {
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Reason")
        problem: sheet.form.reasonProblem
        UField {
            id: reason
            objectName: "exceptionReason"
            width: parent.width
            text: sheet.form.reason
            wrong: sheet.form.reasonProblem !== ""
            Accessible.name: qsTr("Reason")
            onTextEdited: sheet.form.reason = text
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Until")
        problem: sheet.form.untilProblem
        Row {
            spacing: 4
            UField {
                objectName: "exceptionUntil"
                width: 140
                text: sheet.form.until
                wrong: sheet.form.untilProblem !== ""
                Accessible.name: qsTr("Last day of the exception, year-month-day")
                onTextEdited: sheet.form.until = text
            }
            UInfo {
                about: qsTr("exceptions")
                article: "compliance-rules"
                words: qsTr("Its last day, in UTC. Until then a failure counts as “Excepted”, neither failing nor compliant. “Run fix” leaves these machines out. It also ends when the rule's test or group changes.")
            }
        }
    }
}
