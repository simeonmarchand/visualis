import QtQuick
import Visualis.Ui

// Counts its popup in OpenDialogs while `open`, so the keys leave the output alone: declare
// one inside the popup with `open: <popup>.visible`. It leaves the count when it's destroyed
// with the popup, so a popup that goes while open (in a Loader, say) can't block the keys.
QtObject {
    id: tracker

    property bool open: false

    onOpenChanged: OpenDialogs.track(tracker, open)
    Component.onCompleted: OpenDialogs.track(tracker, open)
    Component.onDestruction: OpenDialogs.track(tracker, false)
}
