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

    onOpenChanged: OpenDialogs.track(tracker, open)
    Component.onCompleted: OpenDialogs.track(tracker, open)
    Component.onDestruction: OpenDialogs.track(tracker, false)
}
