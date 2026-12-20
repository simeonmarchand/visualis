import QtQuick
import Visualis.Ui

// A button that shows a mapping's key. Click it, then press the key. A second click cancels. The
// Mappings pane (#381) and a slide's Hot Key… (#532) use it.
VButton {
    id: button

    // The key it shows, as InputMappings.keyText writes it; "" for none.
    property string key: ""
    property bool capturing: false

    signal captured(string key)

    text: capturing ? "Press a key…" : key !== "" ? key : "No key"
    onClicked: {
        capturing = !capturing
        if (capturing)
            forceActiveFocus()
    }
    onActiveFocusChanged: if (!activeFocus) capturing = false
    Keys.onPressed: event => {
        if (!capturing) {
            event.accepted = false   // Tab and Space work as on any button
            return
        }
        const text = InputMappings.keyText(event.key, event.modifiers)
        if (text === "")
            return   // a modifier on its own: wait for the key
        event.accepted = true
        capturing = false
        button.captured(text)
    }
}
