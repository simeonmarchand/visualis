pragma Singleton

import QtQuick

// The dialogs open now, across the app. Main ignores its output keys, the shortcuts that control
// the output, while `count` is above zero (#280). VDialog, VColorDialog, VMenu and VComboBox count
// themselves. Any other item that should block the output keys while it's open declares a
// CountsAsOpen instead of calling track().
QtObject {
    readonly property int count: _open.length

    // It's a set rather than a counter, so a repeated call can't push `count` below the number of
    // open dialogs. A close followed by the destruction is one such repeat. The code replaces the
    // set rather than changing it in place, so `count` updates.
    property var _open: []

    function track(dialog: QtObject, open: bool) {
        const has = _open.includes(dialog)
        if (open && !has)
            _open = _open.concat([dialog])
        else if (!open && has)
            _open = _open.filter(d => d !== dialog)
    }
}
