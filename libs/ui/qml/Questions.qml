import QtQuick
import Updraft.Style

// The sheets that ask before something is done. What they are about was fixed when they were begun.
Item {
    id: all
    required property ProductPage page
    property int matter: ProductPage.Nothing
    Connections {
        target: all.page
        function onAsked(): void {
            all.matter = all.page.matter;
            sure.visible = [ProductPage.RollBack, ProductPage.Skip, ProductPage.Stop].includes(all.matter);
            later.visible = all.matter === ProductPage.Later;
            channel.visible = all.matter === ProductPage.Channel;
        }
    }
    USheet {
        id: sure
        objectName: "sure"
        title: all.page.question
        words: all.page.consequence
        verb: all.page.verb
        danger: true
        onAccepted: all.page.confirm()
        onRejected: all.page.forget()
    }
    USheet {
        id: later
        objectName: "laterSheet"
        readonly property string problem: visible ? all.page.timeProblem(day.currentIndex, time.text) : ""
        title: all.page.question
        verb: all.page.verb
        first: day
        ready: problem === ""
        onAboutToShow: {
            day.model = all.page.days();
            day.currentIndex = all.page.suggestedDay();
            time.text = all.page.suggestedTime();
        }
        onAccepted: all.page.installAt(day.currentIndex, time.text)
        onRejected: all.page.forget()
        FormField {
            width: parent.width
            label: qsTr("Day")
            USelect {
                id: day
                objectName: "day"
                width: parent.width
                Accessible.name: qsTr("Day")
            }
        }
        FormField {
            width: parent.width
            label: qsTr("Time")
            problem: later.problem
            UField {
                id: time
                objectName: "time"
                width: 120
                wrong: later.problem !== ""
                Accessible.name: qsTr("Time")
                Accessible.description: later.problem
                onAccepted: {
                    if (later.ready) {
                        later.accept();
                    }
                }
            }
        }
    }
    USheet {
        id: channel
        objectName: "channelSheet"
        readonly property bool typed: list.currentIndex === list.count - 1
        readonly property string chosen: typed ? other.text : list.currentText
        readonly property string problem: visible ? all.page.channelProblem(chosen) : ""
        title: all.page.question
        words: all.page.consequence
        verb: all.page.verb
        first: list
        ready: problem === ""
        onAboutToShow: {
            list.model = [...all.page.channels(), qsTr("Another one")];
            list.currentIndex = Math.max(0, all.page.channels().indexOf(all.page.channel));
            other.text = "";
        }
        onAccepted: all.page.changeChannel(chosen)
        onRejected: all.page.forget()
        FormField {
            width: parent.width
            label: qsTr("Channel")
            hint: channel.typed ? "" : channel.problem
            USelect {
                id: list
                objectName: "channelList"
                width: parent.width
                Accessible.name: qsTr("Channel")
            }
        }
        FormField {
            id: named
            width: parent.width
            visible: channel.typed
            label: qsTr("Name")
            problem: other.text === "" ? "" : channel.problem
            hint: qsTr("As the publisher named it")
            UField {
                id: other
                objectName: "channelName"
                width: parent.width
                maximumLength: 64
                wrong: named.problem !== ""
                Accessible.name: qsTr("Name of the channel")
                onAccepted: {
                    if (channel.ready) {
                        channel.accept();
                    }
                }
            }
        }
    }
}
