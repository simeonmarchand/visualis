import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T

// Blocks the second click of a double-click that closes its popup (#464). The popup closes on
// the first click. Without the guard, the second click of a double-click on a closing button or on
// the scrim lands on whatever was under the popup, such as a slide tile, and that tile goes live.
// Declare one inside the popup with `popup: <popup>`.
//
// While the popup is open, the guard records each press and lets it through. After the popup
// closes, the guard blocks a press that falls within the double-click distance and interval of
// the last press, which Qt would count as the second click of a double-click. A close by key or
// from code with no recent press blocks nothing. The guard ignores keys.
//
// The root is a QtObject, like CountsAsOpen. An Item declared in a popup would become part of
// the popup's content, and a popup with one content item takes that item's size.
QtObject {
    id: guard

    required property T.Popup popup

    property point _pressedAt
    property double _pressedTime: 0   // ms since the epoch

    readonly property Item _layer: Item {
        // This sits in the window's content item, above the overlay rather than inside it. The
        // overlay accepts every click while it has a child, and its other children never see a
        // press on the scrim.
        parent: guard.popup.Overlay.overlay ? guard.popup.Overlay.overlay.parent : null
        anchors.fill: parent
        z: 1e9   // over the overlay, so also over any popup still open under this one

        PointHandler {
            enabled: guard.popup.visible
            onActiveChanged: {
                if (active) {
                    guard._pressedAt = point.position
                    guard._pressedTime = Date.now()
                }
            }
        }

        MouseArea {
            readonly property real reach: Application.styleHints.mouseDoubleClickDistance
            visible: swallowing.running
            x: guard._pressedAt.x - reach
            y: guard._pressedAt.y - reach
            width: 2 * reach
            height: 2 * reach
        }
    }

    readonly property Timer _swallowing: Timer { id: swallowing }

    readonly property Connections _popupConnections: Connections {
        target: guard.popup

        function onClosed() {
            const left = guard._pressedTime + Application.styleHints.mouseDoubleClickInterval - Date.now()
            if (left > 0) {
                swallowing.interval = left
                swallowing.restart()
            }
        }

        // A reopened popup receives clicks immediately. A press from the previous time it was
        // open can't make the guard block a click when the popup next closes.
        function onAboutToShow() {
            swallowing.stop()
            guard._pressedTime = 0
        }
    }
}
