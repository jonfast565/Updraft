pragma ComponentBehavior: Bound
import QtQuick
import Updraft.Packager
import Updraft.Style
import Updraft.Fleet.Forms

Column {
    id: review
    required property SendDesk desk
    readonly property ActionForm plain: desk.form as ActionForm
    spacing: 8
    Item {
        width: parent.width
        height: Math.max(said.height, info.height)
        UText {
            id: said
            objectName: "sentence"
            width: parent.width - info.width - 4
            text: review.desk.sentence
            font.weight: Font.DemiBold
        }
        UInfo {
            id: info
            anchors.right: parent.right
            about: qsTr("this command")
            words: review.desk.about
        }
    }
    UText {
        objectName: "forWhom"
        width: parent.width
        text: qsTr("For: %1").arg(review.desk.target.text)
    }
    SendReach {
        width: parent.width
        desk: review.desk
    }
    Repeater {
        model: review.desk.losses.map(t => ({
                    text: t,
                    tone: 5
                })).concat(review.desk.cautions.map(t => ({
                    text: t,
                    tone: 4
                })))
        Item {
            id: line
            required property var modelData
            width: review.width
            height: told.height
            UIcon {
                width: 16
                height: 16
                y: 1
                name: UIcon.Alert
                color: Theme.tones[line.modelData.tone]
            }
            UText {
                id: told
                x: 24
                width: parent.width - x
                text: line.modelData.text
            }
        }
    }
    UCheck {
        objectName: "understood"
        visible: review.desk.losses.length > 0
        width: parent.width
        text: qsTr("I understand that this cannot be undone")
        on: review.desk.understood
        onClicked: review.desk.understood = !review.desk.understood
    }
    FormField {
        visible: review.desk.mustCount > 0
        width: parent.width
        label: qsTr("Type %1, the number of machines").arg(review.desk.mustCount)
        UField {
            objectName: "counted"
            width: 120
            text: review.desk.counted
            Accessible.name: qsTr("Number of machines")
            onTextEdited: review.desk.counted = text
        }
    }
    UCheck {
        objectName: "anyTime"
        visible: review.plain?.takesVersion ?? false
        width: parent.width
        text: qsTr("Install even outside the maintenance window")
        on: review.plain?.anyTime ?? false
        onClicked: review.plain.anyTime = !review.plain.anyTime
    }
    FormField {
        visible: review.plain?.takesVersion ?? false
        width: parent.width
        label: qsTr("Licence accepted")
        Row {
            width: parent.width
            spacing: 4
            UField {
                objectName: "license"
                width: 240
                text: review.plain?.license ?? ""
                placeholderText: qsTr("None")
                Accessible.name: qsTr("Licence accepted")
                onTextEdited: review.plain.license = text
            }
            UInfo {
                about: qsTr("the licence")
                words: qsTr("Only for a vendor's own installer whose release names a licence: you accept it for these machines.")
            }
        }
    }
    FormField {
        width: parent.width
        label: qsTr("Valid for")
        USelect {
            objectName: "period"
            width: 140
            model: review.desk.periods
            currentIndex: review.desk.period
            Accessible.name: qsTr("Valid for")
            onActivated: index => review.desk.period = index
        }
    }
    KeyEntry {
        width: parent.width
        model: review.desk.key
    }
    UCheck {
        objectName: "second"
        width: parent.width
        enabled: !review.desk.secondNeeded
        text: review.desk.secondNeeded ? qsTr("Waits for a second approval: your fleet asks for two") : qsTr("Wait for a second approval")
        on: review.desk.second
        onClicked: review.desk.second = !review.desk.second
    }
    UCheck {
        objectName: "showResults"
        visible: !review.desk.second
        width: parent.width
        text: qsTr("Show the results after sending")
        on: review.desk.showResults
        onClicked: review.desk.showResults = !review.desk.showResults
    }
    UText {
        objectName: "sendProblem"
        width: parent.width
        visible: text !== ""
        text: review.desk.problem
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
