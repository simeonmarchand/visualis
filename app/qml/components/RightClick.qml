pragma Singleton

import QtQuick

// The open right-click menu and the target it's for (#570). Each MenuTarget opens its menu through RightClick,
// and the MenuTarget whose key matches `key` is marked.
QtObject {
    id: rightClick

    // The key of the MenuTarget that the open menu is for, or "" when no menu is open.
    readonly property string key: _menu?.visible ? _key : ""

    property VMenu _menu: null
    property string _key: ""

    // Opens the menu of `target` at (x, y) in the target. It doesn't need a mouse event. The menu's corner is a
    // pixel away, so the pointer isn't on the menu and another right-click there opens the menu again.
    function open(target: MenuTarget, x: real, y: real) {
        const menu = target.menuFor(Qt.point(x, y)) as VMenu
        if (!menu)
            return
        // The parent is the window's content, which doesn't move. Qt moves an open menu along with its parent, and a
        // cue can move what the target or the menu is in (#572). With the target as the parent, the menu would also
        // close when a list rebuilds the target's row.
        const parent = target.Window.contentItem
        const at = parent.mapFromItem(target, x, y)
        _key = target.key
        _menu = menu
        menu.popup(parent, at.x + 1, at.y + 1)
    }

    // Whether a menu is open. An opening menu takes the focus before `key` changes, so a field that loses the focus
    // asks this.
    function isOpen(): bool {
        return _menu?.visible ?? false
    }

    // The pointer moved over the menu, and the operator still holds the button that opened it.
    function dragTo(scenePosition: point) {
        if (_menu)
            _menu.currentIndex = _menu.indexUnder(scenePosition)
    }

    // The operator let go of the button. This chooses the item under the pointer. If the pointer is on a submenu's
    // title, on a disabled item or outside the menu, the menu stays open.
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
