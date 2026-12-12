import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T

// Swallows the second click of a double-click that closes its popup (#464). The popup closes at
// once, so the second click of a double-click on a button that closes it, or on its scrim, lands
// on whatever was under it, such as a slide tile that goes live. Declare one inside the popup with
// `popup: <popup>`.
//
// While the popup is open, the guard notes each press without taking it. When the popup closes,
// it takes a press that Qt would count as the second click of a double-click with the last one:
// within the double-click distance and interval. A close by key or from code with no recent press
// swallows nothing. The guard takes no keys.
//
// The root is a QtObject, like CountsAsOpen: an Item declared in a popup would join its content,
// and a popup with one content item takes that item's size.
QtObject {
    id: guard

    required property T.Popup popup

    property point _pressedAt
    property double _pressedTime: 0   // ms since the epoch

    readonly property Item _layer: Item {
        // In the window's content item, over the overlay rather than in it: the overlay takes
        // every click while it has a child, and its other children don't see a press on the scrim.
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

        // The reopened popup takes clicks at once, and a press from its last time open can't
        // arm the guard when it next closes.
        function onAboutToShow() {
            swallowing.stop()
            guard._pressedTime = 0
        }
    }
}
