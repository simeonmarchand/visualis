pragma Singleton

import QtQuick

// The dialogs open now, across the app. Main ignores its output keys, the shortcuts that control
// the output, while `stopsLiveKeys` is true (#280), and its other keys while `count` is above zero.
// VDialog, VColorDialog, VMenu and VComboBox count themselves. Any other item that should block the
// output keys while it's open declares a CountsAsOpen instead of calling track(). cancelUnattended()
// cancels dialogs left open in another window (#442).
QtObject {
    readonly property int count: _open.length
    // Whether an open dialog stops the live keys. A dialog with duringService doesn't stop them (#580, #613).
    readonly property bool stopsLiveKeys: _open.some(d => d.liveQuestion === null)
    // The dialog with duringService that opened last, or null. Esc closes it. Return closes it too if it has
    // returnCancels. The other live keys work.
    readonly property var question: _open.filter(d => d.liveQuestion !== null).pop()?.liveQuestion ?? null

    // It's a set rather than a counter, so a repeated call can't push `count` below the number of
    // open dialogs. A close followed by the destruction is one such repeat. The code replaces the
    // set rather than changing it in place, so `count` updates.
    property var _open: []

    // Cancels the dialogs that the operator may have left open. Main emits this with null when the operator
    // goes back to a window that the output keys drive, or changes mode. A side window emits it with itself
    // when it closes, and only its own dialogs, dropdowns and menus are cancelled.
    // It cancels:
    // - Every open VColorDialog (#442), but not when a side window closes. On macOS the colour picker is the
    //   native colour panel, which doesn't block the main window. The operator can click back into the main
    //   window with the picker still open, and the picker would keep blocking the output keys. The picker
    //   applies its colour only on OK.
    // - Every open VDialog, VComboBox and VMenu in a side window, such as Settings (#614, #570). Anything
    //   typed in the dialog is lost.
    signal cancelUnattended(closedWindow: var)

    function track(dialog: QtObject, open: bool) {
        const has = _open.includes(dialog)
        if (open && !has)
            _open = _open.concat([dialog])
        else if (!open && has)
            _open = _open.filter(d => d !== dialog)
    }
}
