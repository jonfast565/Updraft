pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style

// The text of a script being written, with its line numbers. It holds text and changes nothing by itself.
FocusScope {
    id: pad
    property alias script: doc
    property alias area: words
    property alias interpreter: doc.interpreter
    property int size: Theme.body
    readonly property int usual: 13
    implicitWidth: 560
    implicitHeight: 320

    ScriptDocument {
        id: doc
        area: words
        dark: Theme.dark
        onLeave: forward => words.nextItemInFocusChain(forward).forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    FontMetrics {
        id: letters
        font: words.font
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.page
    }
    Rectangle {
        id: rail
        width: numbers.width
        height: pad.height
        color: Theme.panel
    }
    LineNumbers {
        id: numbers
        width: 16 + letters.averageCharacterWidth * Math.max(3, String(doc.lines).length)
        height: pad.height
        script: doc
        offset: view.contentY - words.topPadding
        font: words.font
        color: Theme.muted
        strong: Theme.ink
        wrong: Theme.tones[5]
        Accessible.ignored: true
    }
    Flickable {
        id: view
        anchors {
            left: numbers.right
            right: pad.right
            top: pad.top
            bottom: pad.bottom
        }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        T.ScrollBar.horizontal: UScroll {
            orientation: Qt.Horizontal
            implicitHeight: 10
        }
        T.TextArea.flickable: T.TextArea {
            id: words
            objectName: "script"
            focus: true
            leftPadding: 8
            rightPadding: 16
            topPadding: 6
            bottomPadding: 16
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.NoWrap
            font.family: Theme.mono
            font.pixelSize: pad.size
            tabStopDistance: letters.advanceWidth(" ") * 4
            color: Theme.ink
            selectionColor: Theme.accent
            selectedTextColor: Theme.onAccent
            selectByMouse: true
            persistentSelection: true
            Accessible.name: qsTr("Script")
            Accessible.description: qsTr("Tab indents. F6 moves on to the next part of the window.")
            Keys.onPressed: event => {
                event.accepted = doc.key(event.key, event.modifiers);
            }
            onActiveFocusChanged: {
                if (!activeFocus) {
                    doc.dismiss();
                }
            }
            background: Item {
                Rectangle {
                    x: view.contentX
                    y: words.cursorRectangle.y
                    width: view.width
                    height: words.cursorRectangle.height
                    color: Theme.accent
                    opacity: Theme.dark ? 0.16 : 0.08
                }
                Repeater {
                    model: doc.partner < 0 ? [] : [doc.bracket, doc.partner]
                    Rectangle {
                        required property int modelData
                        readonly property rect place: words.length > modelData ? words.positionToRectangle(modelData) : Qt.rect(0, 0, 0, 0)
                        x: place.x
                        y: place.y
                        height: place.height
                        width: letters.advanceWidth("(")
                        color: Theme.accent
                        opacity: 0.35
                    }
                }
            }
        }
    }
    ProblemMarks {
        anchors.fill: view
        clip: true
        script: doc
        offset: Qt.point(view.contentX - words.leftPadding, view.contentY - words.topPadding)
        error: Theme.tones[5]
        warning: Theme.tones[4]
    }
    HoverHandler {
        id: over
        readonly property point at: {
            view.contentY;
            return pad.mapToItem(words, point.position.x, point.position.y);
        }
        readonly property int place: hovered ? words.positionAt(at.x, at.y) : -1
        readonly property bool near: place >= 0 && Math.abs(words.positionToRectangle(place).x - at.x) < 16
    }
    UTip {
        objectName: "problemTip"
        shown: over.near && text !== "" && doc.words.length === 0
        text: {
            doc.line;
            return over.place < 0 ? "" : doc.problemAt(over.place);
        }
        x: over.point.position.x
        y: over.point.position.y + 18
    }
    WheelHandler {
        acceptedModifiers: Qt.ControlModifier
        onWheel: event => pad.size = Math.max(9, Math.min(32, pad.size + (event.angleDelta.y > 0 ? 1 : -1)))
    }
    Rectangle {   // the words that go on from what is typed
        id: offer
        objectName: "words"
        readonly property point at: words.mapToItem(pad, words.cursorRectangle.x, words.cursorRectangle.y + words.cursorRectangle.height)
        visible: doc.words.length > 0
        x: Math.max(0, Math.min(at.x, pad.width - width))
        y: at.y + height > pad.height ? Math.max(0, at.y - words.cursorRectangle.height - height) : at.y
        width: 260
        height: Math.min(8, doc.words.length) * 24 + 8
        color: Theme.raised
        border {
            width: 1
            color: Theme.edge
        }
        ListView {
            id: options
            anchors {
                fill: parent
                margins: 4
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
