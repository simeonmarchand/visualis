pragma Singleton

import QtQuick

// The dialogs open now, across the app. Main's keys stop driving the output while `count` is
// above zero (#280). VDialog and VColorDialog track themselves; anything else that should take
// the keys while it's up calls track() when its `visible` changes.
QtObject {
    readonly property int count: _open.length

    // A set rather than a counter, so a repeated call (a close, then the destruction) can't
    // push the count below what's really open. Replaced, not changed in place, so `count` updates.
    property var _open: []

    function track(dialog: QtObject, open: bool) {
        const has = _open.includes(dialog)
        if (open && !has)
            _open = _open.concat([dialog])
        else if (!open && has)
            _open = _open.filter(d => d !== dialog)
    }
}
