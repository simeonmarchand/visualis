import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The app's popup menu, drawn on the elevated background. While the menu is open, it counts in
// OpenDialogs, so Main ignores the output keys, and the Esc that closes it doesn't clear the
// screen (#283).
Menu {
    id: menu

    // A left click outside the menu only closes it. It doesn't click the slide tile under it (#570). A submenu isn't
    // modal, so its parent menu keeps working.
    modal: !nested
    dim: false
    property bool nested: false   // a submenu. The parent menu's delegate sets it.

    // The menu grows wider than minimumWidth to show its longest label in full, up to
    // maximumWidth. A label too long for maximumWidth ends in an ellipsis.
    property real minimumWidth: 210
    property real maximumWidth: 400

    // The Basic style's menu list has no implicit width, so the menu would stay at its
    // background's width and cut off longer labels (#281).
    readonly property real widestItem: {
        let widest = 0
        for (let i = 0; i < count; ++i)
            widest = Math.max(widest, (itemAt(i) as VMenuItem)?.offered === false ? 0 : itemAt(i)?.implicitWidth ?? 0)
        return widest
    }

    // The separators that have a shown item on both sides. Where several separators are next to each other, this has
    // only the first.
    readonly property var separatorsToShow: {
        const shown = []
        let waiting = null
        let anyItem = false
        for (let i = 0; i < count; ++i) {
            const entry = itemAt(i)
            if (entry instanceof VMenuSeparator) {
                if (anyItem && waiting === null)
                    waiting = entry
            } else if ((entry as VMenuItem)?.offered ?? true) {
                if (waiting !== null)
                    shown.push(waiting)
                waiting = null
                anyItem = true
            }
        }
        return shown
    }
    onSeparatorsToShowChanged: {
        for (let i = 0; i < count; ++i) {
            const separator = itemAt(i) as VMenuSeparator
            if (separator)
                separator.offered = separatorsToShow.includes(separator)
        }
    }

    // The list knows its height only after it has placed its items. When the list grows, its first height is a guess.
    // The menu would then open at its old height, and items past that end would take no clicks until the next frame.
    contentHeight: {
        let height = 0
        for (let i = 0; i < count; ++i)
            height += itemAt(i)?.height ?? 0
        return height
    }
    // Places the items at once. The list would place them only at the next frame. Until then, a quick click could hit
    // the wrong item or none, and the list could use the arrow keys to scroll.
    function placeItems() {
        (contentItem as ListView).forceLayout()
    }
    onOpened: placeItems()
    onHeightChanged: {
        if (visible)
            placeItems()
    }

    // Qt hides an open submenu with its parent menu but doesn't close it, so it would show again the next time.
    onAboutToHide: {
        for (let i = 0; i < count; ++i)
            (itemAt(i) as VMenuItem)?.subMenu?.close()
    }

    // Whether the menu or one of its open submenus covers a point of the window.
    function covers(scenePosition: point): bool {
        const box = contentItem.parent
        if (box.contains(box.mapFromItem(null, scenePosition)))
            return true
        for (let i = 0; i < count; ++i) {
            const sub = (itemAt(i) as VMenuItem)?.subMenu as VMenu
            if (sub?.visible && sub.covers(scenePosition))
                return true
        }
        return false
    }

    // The index of the item at a point of the window, or -1. This is for a pointer whose button was pressed before
    // the menu opened, because the menu gets no hover events from it.
    function indexUnder(scenePosition: point): int {
        const list = contentItem as ListView
        const at = list.mapFromItem(null, scenePosition)
        return list.contains(at) ? list.indexAt(at.x + list.contentX, at.y + list.contentY) : -1
    }

    implicitWidth: Math.min(Math.max(minimumWidth, widestItem + leftPadding + rightPadding), maximumWidth)
    padding: Theme.xs
    // When this is false, the parent menu leaves this submenu out.
    property bool offered: true
    delegate: VMenuItem {
        offered: (subMenu as VMenu)?.offered ?? true
        enabled: subMenu?.enabled ?? true
        onSubMenuChanged: {
            const sub = subMenu as VMenu
            if (sub)
                sub.nested = true
        }
    }

    CountsAsOpen {
        open: menu.visible
        // The open menu's own window, because a menu can have no parent.
        window: menu.contentItem?.Window.window ?? null
        onLeftOpen: menu.dismiss()
    }
    // The menu closes on the first click of a double-click on an item, so the second click would
    // land on whatever is under it, such as a slide tile (#490). A submenu is a VMenu with its own guard.
    SecondClickGuard {
        popup: menu
        // A right-click elsewhere closes the menu, and the same click opens the menu for the new place.
        onRightPressed: scenePosition => {
            if (!menu.nested && !menu.covers(scenePosition))
                menu.dismiss()
        }
    }

    background: Rectangle {
        implicitWidth: menu.minimumWidth
        radius: Theme.radiusMd
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }
}
