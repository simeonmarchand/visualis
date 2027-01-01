import QtQuick
import QtQuick.Templates as T
import Visualis.Ui

// This menu item does what a button on screen does (#572). It clicks the button, so the two always do the same
// thing. The item is disabled whenever the button is.
//
// Most of these buttons are toggles. A MIDI cue or a key on another window can change what's live while the menu is
// open. The item stays as it was when the menu opened, so nothing moves under the pointer. The item does nothing if
// the button's action no longer matches the label, or if the button is now for another file, timer or message.
VMenuItem {
    id: item

    required property T.AbstractButton button

    // These say what the button does now. Set these and not VMenuItem's own properties, which depend on `opened`.
    property string label: button.text
    property string key: ""          // as shortcutText
    property bool on: false          // checked
    property bool applies: true      // as offered
    property string about: ""        // the id of what the button acts on, if a cue can replace it

    readonly property var now: ({ label: label, key: key, on: on, applies: applies, about: about })
    // This is `now` as it was when the menu opened.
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
        if (Object.keys(now).every(k => now[k] === opened[k]))
            button.click()
    }
}
