pragma Singleton

import QtQuick

// The dialogs open now, across the app. Main ignores its output keys, the shortcuts that control
// the output, while `stopsLiveKeys` is true (#280), and its other keys while `count` is above zero.
// VDialog, VColorDialog, VMenu and VComboBox count themselves. Any other item that should block the
// output keys while it's open declares a CountsAsOpen instead of calling track(). cancelUnattended()
// closes dialogs left open in another window (#442).
QtObject {
    readonly property int count: _open.length
    // Whether an open dialog stops the live keys. The questions that can come up during a service don't (#580).
    readonly property bool stopsLiveKeys: _open.some(d => d.liveQuestion === null)
    // The last such question opened, or null. Esc and Return cancel it, and the other live keys work.
    readonly property var question: _open.filter(d => d.liveQuestion !== null).pop()?.liveQuestion ?? null

    // It's a set rather than a counter, so a repeated call can't push `count` below the number of
    // open dialogs. A close followed by the destruction is one such repeat. The code replaces the
    // set rather than changing it in place, so `count` updates.
    property var _open: []

    // Closes the dialogs the operator may have left open, as Cancel would. Main emits this when the operator
    // goes back to a window the output keys drive, or changes mode. A side window emits it when it closes.
    // - Every open VColorDialog (#442). On macOS a colour picker is the native colour panel, which doesn't
    //   block the main window. The operator can click back into the main window with the picker still open,
    //   and the open picker would keep blocking the output keys. It applies its colour only on OK.
    // - Every open VDialog in a side window, such as Settings (#614). What was typed in it is lost.
    signal cancelUnattended()

    function track(dialog: QtObject, open: bool) {
        const has = _open.includes(dialog)
        if (open && !has)
            _open = _open.concat([dialog])
        else if (!open && has)
            _open = _open.filter(d => d !== dialog)
    }
}
