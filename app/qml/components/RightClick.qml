pragma Singleton

import QtQuick

// The right-click menu that's open and what it's about (#570). Each MenuTarget opens its menu through here,
// and the one whose key matches `key` is marked.
QtObject {
    id: rightClick

    // The key of the MenuTarget that the open menu is about, or "" when no menu is open.
    readonly property string key: _menu?.visible ? _key : ""

    property VMenu _menu: null
    property string _key: ""

    // Opens the menu of `target` at (x, y) in the target. It doesn't need a mouse event. The corner is a pixel away,
    // so that the pointer isn't on the menu, and another right-click there opens the menu again.
    function open(target: MenuTarget, x: real, y: real) {
        const menu = target.menuFor() as VMenu
        if (!menu)
            return
        // The menu keeps its own parent. With the target as its parent, it would close when a list
        // rebuilds the target's row.
        const parent = menu.parent ?? target.Window.contentItem
        const at = parent.mapFromItem(target, x, y)
        _key = target.key
        _menu = menu
        menu.popup(parent, at.x + 1, at.y + 1)
    }

    // The pointer moved over the menu with the button held since the press that opened it.
    function dragTo(scenePosition: point) {
        if (_menu)
            _menu.currentIndex = _menu.indexUnder(scenePosition)
    }

    // The button was let go. This chooses the item under the pointer. On a submenu's title, a disabled item or
    // outside the menu, the menu stays open.
    function dropAt(scenePosition: point) {
        const item = _menu?.itemAt(_menu.indexUnder(scenePosition)) as VMenuItem
        if (item?.enabled && item.subMenu === null)
            item.click()
    }

    // A menu can also open from a button, which marks nothing.
    readonly property Connections _closing: Connections {
        target: rightClick._menu
        function onClosed() { rightClick._menu = null }
    }
}
