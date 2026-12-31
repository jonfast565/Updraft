pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Forms

// The text of a rule. Tab goes on to the next control, or takes the word on offer.
FocusScope {
    id: pad
    property alias area: written
    property alias text: written.text
    property alias rules: doc
    property bool wrong: false
    property alias onlyCondition: doc.onlyCondition
    implicitHeight: 200
    RuleDocument {
        id: doc
        area: written
        dark: Theme.dark
    }
    Rectangle {
        anchors.fill: parent
        color: Theme.page
        border.width: written.activeFocus ? 2 : 1
        border.color: pad.wrong ? Theme.tones[5] : written.activeFocus ? Theme.accent : Theme.edge
    }
    Flickable {
        id: view
        anchors {
            fill: parent
            margins: 2
        }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        T.TextArea.flickable: T.TextArea {
            id: written
            objectName: "ruleText"
            focus: true
            leftPadding: 7
            rightPadding: 14
            topPadding: 5
            bottomPadding: 8
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            font.family: Theme.mono
            font.pixelSize: Theme.body
            color: Theme.ink
            selectionColor: Theme.accent
            selectedTextColor: Theme.onAccent
            selectByMouse: true
            Accessible.name: qsTr("Rule text")
            Keys.onPressed: event => {
                event.accepted = doc.key(event.key, event.modifiers);
                if (event.accepted || event.key !== Qt.Key_Tab && event.key !== Qt.Key_Backtab) {
                    return;
                }
                const on = event.key === Qt.Key_Tab;
                nextItemInFocusChain(on).forceActiveFocus(on ? Qt.TabFocusReason : Qt.BacktabFocusReason);
                event.accepted = true;
            }
            onActiveFocusChanged: {
                if (!activeFocus) {
                    doc.dismiss();
                }
            }
        }
    }
    UText {
        x: 9
        y: 7
        visible: written.length === 0 && !doc.onlyCondition
        text: "rule disk-space \"10 GB free\": disk.free >= 10 GB"
        font.family: Theme.mono
        font.pixelSize: Theme.body
        color: Theme.muted
        Accessible.ignored: true
    }
    Rectangle {
        id: offer
        objectName: "ruleWords"
        readonly property point at: {
            view.contentY;
            return written.mapToItem(pad, written.cursorRectangle.x, written.cursorRectangle.y + written.cursorRectangle.height);
        }
        visible: doc.words.length > 0
        x: Math.max(0, Math.min(at.x, pad.width - width))
        y: at.y + height > pad.height ? Math.max(0, at.y - written.cursorRectangle.height - height) : at.y
        width: 260
        height: Math.min(6, doc.words.length) * 24 + 2
        color: Theme.raised
        border {
            width: 1
            color: Theme.edge
        }
        ListView {
            id: options
            anchors {
                fill: parent
                margins: 1
            }
            clip: true
            model: doc.words
            currentIndex: doc.choice
            boundsBehavior: Flickable.StopAtBounds
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Completions")
            delegate: Rectangle {
                id: option
                required property string modelData
                required property int index
                width: options.width
                height: 24
                color: index === doc.choice ? Theme.selected : "transparent"
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData
                Accessible.selected: index === doc.choice
                UText {
                    x: 8
                    width: parent.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: option.modelData
                    font.family: Theme.mono
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                }
                TapHandler {
                    onTapped: doc.take(option.modelData)
                }
            }
        }
    }
}
