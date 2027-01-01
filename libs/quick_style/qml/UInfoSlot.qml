pragma ComponentBehavior: Bound
import QtQuick

// The place behind a label where its explanation goes. Only what is explained gets a button: a list has many rows.
Loader {
    id: slot
    property string about
    property string words
    property string article
    active: words !== ""
    visible: active
    sourceComponent: UInfo {
        height: 20
        about: slot.about
        words: slot.words
        article: slot.article
    }
}
