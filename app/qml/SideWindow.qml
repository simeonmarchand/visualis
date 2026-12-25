import QtQuick
import Visualis.Ui

// A window that opens alongside the operator window, for Settings or an output in a window (#424). Either
// this window or the operator window can be in front.
Window {
    id: root

    // The window opens over the operator window. It never opens on a display that an output may now cover,
    // because outputs sit above the menu bar.
    required property Window operatorWindow
    // How far right of and below the operator window's center it opens, so that several windows don't
    // hide each other.
    property int cascade: 0

    // An independent window, not one tied to the operator window.
    transientParent: null

    // A dialog left open in a closed window would block the output keys (#614).
    onVisibleChanged: if (!visible) OpenDialogs.cancelUnattended(root)

    // Opens the window, or brings it to the front as it is.
    function bringForward() {
        // A window that's already visible on the operator's screen stays where it is. A hotplug may have
        // moved a hidden window, so that one opens over the operator window. Screens are compared by
        // position, because each read of `screen` is a new object and identical displays share a name.
        const onOperatorScreen = visible
            && screen.virtualX === operatorWindow.screen.virtualX && screen.virtualY === operatorWindow.screen.virtualY
        if (!onOperatorScreen) {
            screen = operatorWindow.screen
            x = operatorWindow.x + (operatorWindow.width - width) / 2 + cascade
            y = operatorWindow.y + (operatorWindow.height - height) / 2 + cascade
        }
        // show() also returns a zoomed or full-screen window to its normal size.
        if (!onOperatorScreen || visibility === Window.Minimized)
            show()
        raise()
        requestActivate()
    }
}
