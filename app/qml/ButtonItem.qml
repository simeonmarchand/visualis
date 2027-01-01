import QtQuick
import QtQuick.Templates as T
import Visualis.Ui

// A menu item that does what a button on screen does (#572). It clicks the button, so the item and the button can't
// come to do different things, and both are off at the same time.
VMenuItem {
    required property T.AbstractButton button

    text: button.text
    enabled: button.enabled
    onTriggered: button.click()
}
