pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Style
import Updraft.Fleet.People

// What is gone, and what to do about it, in order.
Column {
    id: page
    required property LostKeyGuide guide
    Column {
        x: Theme.pad
        width: parent.width - 2 * x
        topPadding: 10
        spacing: 8
        Column {
            width: parent.width
            Repeater {
                model: page.guide.choices
                URadio {
                    required property int index
                    required property string modelData
                    objectName: "lost" + index
                    width: parent.width
                    text: modelData
                    checked: page.guide.what === index
                    onClicked: page.guide.what = index
                }
            }
        }
        FormField {
            visible: page.guide.what === LostKeyGuide.Person
            width: parent.width
            label: qsTr("Whose key")
            USelect {
                objectName: "lostPerson"
                width: Math.min(300, parent.width)
                model: page.guide.people
                currentIndex: page.guide.person
                Accessible.name: qsTr("Whose key")
                onActivated: index => page.guide.person = index
            }
        }
        Row {
            visible: page.guide.words !== ""
            width: parent.width
            spacing: 4
            UText {
                objectName: "lostWords"
                width: Math.min(implicitWidth, parent.width - more.width - 4)
                text: page.guide.words
            }
            UInfo {
                id: more
                about: qsTr("lost and stolen keys")
                article: "lost-or-stolen-key"
                words: qsTr("A revoked key approves nothing more on a machine once that has the new trust file. A machine that is off trusts it until it is back, or until the key's certificate ends. What the key approved before, such as the policy and releases, has to be approved again with another one.")
            }
        }
    }
    Item {
        width: 1
        height: 10
        visible: page.guide.steps.count > 0
    }
    Rectangle {
        visible: page.guide.steps.count > 0
        width: parent.width
        height: 1
        color: Theme.line
    }
    Repeater {
        model: page.guide.steps
        Item {
            id: step
            required property int index
            required property string key
            required property string text
            required property string verb
            required property string whyNot
            required property bool done
            objectName: "step-" + key
            width: page.width
            height: Math.max(said.height, act.height) + 17
            Accessible.role: Accessible.ListItem
            Accessible.name: (done ? qsTr("Done: %1") : qsTr("Step %1: %2").arg(index + 1)).arg(text)
            UText {
                x: Theme.pad
                y: 8
                visible: !step.done
                text: step.index + 1
                font.weight: Font.DemiBold
                Accessible.ignored: true
            }
            UIcon {
                x: Theme.pad - 2
                y: 9
                visible: step.done
                width: 16
                height: 16
                name: UIcon.Tick
                color: Theme.tones[3]
            }
            Column {
                id: said
                x: Theme.pad + 22
                y: 8
                width: parent.width - x - Theme.pad - (act.visible ? act.width + 10 : 0)
                spacing: 3
                UText {
                    width: parent.width
                    text: step.text
                    Accessible.ignored: true
                }
                UText {
                    objectName: "why-" + step.key
                    width: parent.width
                    visible: text !== ""
                    text: step.done ? qsTr("Done") : step.whyNot
                    color: Theme.muted
                    font.pixelSize: Theme.small
                }
            }
            UButton {
                id: act
                objectName: "take-" + step.key
                visible: step.verb !== "" && !step.done
                anchors {
                    right: parent.right
                    rightMargin: Theme.pad
                }
                y: 6
                text: step.verb
                Accessible.name: step.verb + " " + step.text
                enabled: why === ""
                why: step.whyNot
                onClicked: page.guide.take(step.key)
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
    }
}
