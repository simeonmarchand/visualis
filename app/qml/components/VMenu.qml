import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The app's popup menu, drawn on the elevated background. While the menu is open, it counts in
// OpenDialogs, so Main ignores the output keys, and the Esc that closes it doesn't clear the
// screen (#283).
Menu {
    id: menu

    // The menu grows wider than minimumWidth to show its longest label in full, up to
    // maximumWidth. A label too long for maximumWidth ends in an ellipsis.
    property real minimumWidth: 210
    property real maximumWidth: 400

    // The Basic style's menu list has no implicit width, so the menu would stay at its
    // background's width and cut off longer labels (#281).
    readonly property real widestItem: {
        let widest = 0
        for (let i = 0; i < count; ++i)
            widest = Math.max(widest, itemAt(i)?.implicitWidth ?? 0)
        return widest
    }

    implicitWidth: Math.min(Math.max(minimumWidth, widestItem + leftPadding + rightPadding), maximumWidth)
    padding: Theme.xs
    // False leaves this menu out of the menu it is a submenu of.
    property bool offered: true
    delegate: VMenuItem {
        readonly property bool offered: (subMenu as VMenu)?.offered ?? true
        visible: offered
        // Not from `visible`, which is false until the menu shows. The items would then move just after
        // it opens, under the click.
        height: offered ? implicitHeight : 0
    }

    CountsAsOpen { open: menu.visible }
    // The menu closes on the first click of a double-click on an item, so the second click would
    // land on whatever is under it, such as a slide tile (#490). A submenu is a VMenu with its own guard.
    SecondClickGuard { popup: menu }

    background: Rectangle {
        implicitWidth: menu.minimumWidth
        radius: Theme.radiusMd
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }
}
