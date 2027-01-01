import QtQuick
import QtQuick.Templates as T
import Visualis.Ui

// A menu item that does what a button on screen does (#572). It clicks the button, so the two can't come to do
// different things, and both are off at the same time.
//
// Most of these buttons are toggles, and a MIDI cue or a key on another window can change what's live while the menu
// is open. So the item stays as it was when the menu opened, and nothing moves under the pointer. If the button would
// now do something else than the label says, the item does nothing.
VMenuItem {
    id: item

    required property T.AbstractButton button

    // What the button does now. Set these and not VMenuItem's own properties, which follow `opened`.
    property string label: button.text
    property string key: ""          // as shortcutText
    property bool on: false          // checked
    property bool applies: true      // as offered
    property string about: ""        // the id of what the button acts on, if a cue can replace it

    readonly property var now: ({ label: label, key: key, on: on, applies: applies, about: about })
    // `now` as it was when the menu opened.
    property var opened: ({ label: "", key: "", on: false, applies: true, about: "" })
    Binding on opened {
        when: !(item.menu?.visible ?? false)
        value: item.now
        restoreMode: Binding.RestoreNone
    }

    text: opened.label
    shortcutText: opened.key
    inChoiceList: opened.on
    chosen: opened.on
    offered: opened.applies
    enabled: button.enabled
    onTriggered: {
        if (now.label === opened.label && now.on === opened.on && now.applies === opened.applies
                && now.about === opened.about)
            button.click()
    }
}
