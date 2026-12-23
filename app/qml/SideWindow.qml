import QtQuick

// A window beside the operator window: Settings, or an output in a window (#424). Either window can be
// in front.
Window {
    id: root

    // The window opens over the operator window, never on a display an output may now cover (outputs
    // sit above the menu bar).
    required property Window operatorWindow
    // How far right of and below the operator window's center it opens, so that several don't stack.
    property int cascade: 0

    // Its own window, not one tied to the operator window.
    transientParent: null

    // Opens the window, or brings it to the front as it is.
    function bringForward() {
        // Left where it is when it's already up on the operator's screen. A hidden one may have
        // been moved by a hotplug, so it opens over the operator window. Screens are compared by
        // position: each read of `screen` is a new object, and identical displays share a name.
        const onOperatorScreen = visible
            && screen.virtualX === operatorWindow.screen.virtualX && screen.virtualY === operatorWindow.screen.virtualY
        if (!onOperatorScreen) {
            screen = operatorWindow.screen
            x = operatorWindow.x + (operatorWindow.width - width) / 2 + cascade
            y = operatorWindow.y + (operatorWindow.height - height) / 2 + cascade
        }
        // show() also puts a zoomed or full-screen window back to its normal size.
        if (!onOperatorScreen || visibility === Window.Minimized)
            show()
        raise()
        requestActivate()
    }
}
