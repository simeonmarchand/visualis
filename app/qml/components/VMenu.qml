import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The app's popup menu, drawn on the elevated background. While the menu is open, it counts in
// OpenDialogs, so Main ignores the output keys, and the Esc that closes it doesn't clear the
// screen (#283).
Menu {
    id: menu

    // The menu grows wider than this to fit its widest item.
    property real minimumWidth: 210

    padding: Theme.xs

    CountsAsOpen { open: menu.visible }

    background: Rectangle {
        implicitWidth: menu.minimumWidth
        radius: Theme.radiusMd
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }
}
