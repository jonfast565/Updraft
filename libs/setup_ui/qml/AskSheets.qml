pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style

// What is asked while it runs: whether to stop, and the script's own questions.
Item {
    id: all
    required property SetupWizard wizard
    readonly property SetupQuestion question: wizard.question
    readonly property bool asking: wizard.asking
    readonly property bool scripted: question.open
    onAskingChanged: asking ? halt.open() : halt.close()
    onScriptedChanged: scripted ? said.open() : said.close()
    USheet {
        id: halt
        objectName: "stopSheet"
        bare: true
        title: all.wizard.stopQuestion
        words: qsTranslate("QObject", "What was done so far is undone.")
        first: goOn
        onClosed: all.wizard.goOn()
        Row {
            anchors.right: parent.right
            spacing: 8
            UButton {
                id: goOn
                objectName: "goOn"
                text: qsTranslate("QObject", "Continue")
                onClicked: all.wizard.goOn()
            }
            UButton {
                objectName: "stop"
                kind: "danger"
                text: qsTranslate("QObject", "Stop")
                onClicked: all.wizard.stop()
            }
        }
    }
    USheet {
        id: said
        objectName: "scriptSheet"
        bare: true
        title: all.wizard.title
        first: answers.itemAt(all.question.standard)
        onClosed: all.question.dismiss()
        USelectable {
            objectName: "scriptText"
            width: parent.width
            text: all.question.text
            activeFocusOnTab: false
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            Repeater {
                id: answers
                model: all.question.answers
                UButton {
                    required property int index
                    required property string modelData
                    objectName: "answer" + index
                    text: modelData
                    kind: index === all.question.standard ? "main" : "plain"
                    onClicked: all.question.answer(index)
                }
            }
        }
    }
}
