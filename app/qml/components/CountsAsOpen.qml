import QtQuick
import Visualis.Ui

// Counts its popup in OpenDialogs while `open` is true, so Main ignores the output keys.
// Declare one inside the popup with `open: <popup>.visible`. It leaves the count when the popup
// destroys it. A popup destroyed while open, such as one in a Loader, then can't block the keys
// for good.
QtObject {
    id: tracker

    property bool open: false
    // The dialog, if the live keys keep working while it's open and Return and Esc cancel it (#580).
    // Otherwise null.
    property var liveQuestion: null
    // The window that the popup is in. A popup that can open in a side window, such as Settings, sets it
    // and closes itself in onLeftOpen (#614).
    property var window: null
    // The operator went back to the operator window or closed the side window, with the popup still open.
    // It would block the output keys, and nothing in the operator window would say why.
    signal leftOpen()

    readonly property Connections _unattended: Connections {
        target: OpenDialogs
        enabled: tracker.open && tracker.window instanceof SideWindow
        function onCancelUnattended(closedWindow) {
            if (closedWindow === null || closedWindow === tracker.window)
                tracker.leftOpen()
        }
    }

    onOpenChanged: OpenDialogs.track(tracker, open)
    Component.onCompleted: OpenDialogs.track(tracker, open)
    Component.onDestruction: OpenDialogs.track(tracker, false)
}
