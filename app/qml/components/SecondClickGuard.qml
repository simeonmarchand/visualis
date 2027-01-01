import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import Visualis.Ui

// Blocks the second click of a double-click that closes its popup (#464). The popup closes on
// the first click. Without the guard, the second click of a double-click on a closing button, on
// the scrim, or on a menu item or combo box entry (#490) lands on whatever was under the popup,
// such as a slide tile. That tile then goes live. Declare one inside the popup with `popup: <popup>`.
//
// While the popup is open, the guard records each press and lets it through. After the popup
// closes, the guard blocks a press that falls within the double-click distance and interval of
// the last recorded press, which Qt would count as the second click of a double-click. A close by
// key or from code with no recent press blocks nothing. The guard doesn't check key events. A
// non-modal popup, such as a submenu, passes a press outside it through to the item under it as
// it closes. The guard doesn't count that press, so the whole double-click lands on that item
// (#493). SecondClickFilter implements the guard.
SecondClickFilter {
    id: guard

    required property T.Popup popup

    item: guard.popup.Overlay.overlay
    open: guard.popup.visible
    // The popup's own item, which is the parent of its contentItem.
    within: guard.popup.modal ? null : guard.popup.contentItem?.parent ?? null
}
