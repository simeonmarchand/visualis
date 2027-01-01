pragma Singleton

import QtQuick
import Visualis.Ui

// The open right-click menu and the target it's for (#570). Each MenuTarget opens its menu through RightClick,
// and the MenuTarget whose key matches `key` is marked. Text fields need no MenuTarget. Every field has the same
// TextMenu, which opens from here (#573).
QtObject {
    id: rightClick

    // The key of the MenuTarget that the open menu is for, or "" when no menu is open.
    readonly property string key: _menu?.visible ? _key : ""

    property VMenu _menu: null
    property string _key: ""

    // Opens the menu of `target` at (x, y) in the target. It doesn't need a mouse event.
    function open(target: MenuTarget, x: real, y: real) {
        _fieldFocus.hold(target)   // first, because menuFor can take the focus out of a field
        const menu = target.menuFor(Qt.point(x, y)) as VMenu
        if (menu)
            _show(menu, target.key, target, x, y)
        else
            _fieldFocus.release()
    }

    // The menu's corner is a pixel away from (x, y) in `item`, so the pointer isn't on the menu and another right-click
    // there opens the menu again.
    function _show(menu: VMenu, key: string, item: Item, x: real, y: real) {
        // The parent is the window's content, which doesn't move. Qt moves an open menu along with its parent, and a
        // cue can move what the item or the menu is in (#572). With the item as the parent, the menu would also close
        // when a list rebuilds the item's row.
        const parent = item.Window.contentItem
        const at = parent.mapFromItem(item, x, y)
        _fieldFocus.hold(item)
        _key = key
        _menu = menu
        menu.popup(parent, at.x + 1, at.y + 1)
    }

    // As in Mac menus, the operator can press, drag to an item and let go. A small movement during a click must
    // not choose an item, so the operator must hold the button for a moment and move the pointer.
    // Near the window's edge the menu opens over the pointer, so without the move a long press would choose an item.
    // These take a point of the window, because a list can move the target under a still pointer.
    function pressed(at: point) {
        _pressedAt = at
        _slip.restart()
    }
    // The pointer moved over the menu, and the operator still holds the button that opened it.
    function moved(at: point) {
        if (_menu && _drags(at))
            _menu.currentIndex = _menu.indexUnder(at)
    }
    // The operator let go of the button. This chooses the item under the pointer. If the pointer is on a submenu's
    // title, on a disabled item or outside the menu, the menu stays open.
    function released(at: point) {
        const item = _drags(at) ? _menu?.itemAt(_menu.indexUnder(at)) as VMenuItem : null
        if (item?.enabled && item.subMenu === null)
            item.click()
    }
    function _drags(at: point): bool {
        return !_slip.running && Math.hypot(at.x - _pressedAt.x, at.y - _pressedAt.y)
            >= Application.styleHints.startDragDistance
    }
    property point _pressedAt
    readonly property Timer _slip: Timer {
        interval: Application.styleHints.mouseDoubleClickInterval
    }

    // Every menu item calls this before it acts. A field being typed in then saves, as it does when the operator
    // clicks elsewhere, unless the menu is the one for its text.
    function choosing() {
        if (!(_menu instanceof TextMenu))
            _fieldFocus.release()
    }

    // A menu can also open from a button, which marks nothing.
    readonly property Connections _closing: Connections {
        target: rightClick._menu
        function onClosed() {
            rightClick._menu = null
            // The operator chose nothing, so a field being typed in goes on as it was. Some targets take the focus out
            // of a search field for good, so that the keys drive the slides again.
            const field = rightClick._fieldFocus.field()
            if (field?.visible && !(field instanceof VSearchField))
                field.forceActiveFocus(Qt.PopupFocusReason)
            rightClick._fieldFocus.release()
        }
    }
    readonly property FieldFocusHold _fieldFocus: FieldFocusHold {}

    // The menu that copies `text`. Every CopyTarget shares it, so that a message needs no menu of its own.
    function copyMenu(text: string): VMenu {
        if (!_copyMenu)
            _copyMenu = _newCopyMenu.createObject(rightClick) as VMenu
        _copyMenu.copied = text
        return _copyMenu
    }
    property var _copyMenu: null
    readonly property Component _newCopyMenu: Component {
        VMenu {
            id: copyMenu
            objectName: "copyMenu"
            property string copied
            VMenuItem {
                objectName: "copyMenuCopy"
                text: "Copy"
                onTriggered: Clipboard.copy(copyMenu.copied)
            }
        }
    }

    // Whether a text field is under (x, y) of `target`, in what the target covers.
    function isOverText(target: MenuTarget, x: real, y: real): bool {
        return TextFieldClicks.editorAt(target.covers, target.mapToItem(target.covers, x, y)) !== null
    }

    readonly property Connections _fields: Connections {
        target: TextFieldClicks
        function onPressed(editor, at) {
            rightClick.pressed(editor.mapToItem(null, at.x, at.y))
            rightClick._openTextMenu(editor, at)
        }
        function onMoved(scenePosition) { rightClick.moved(scenePosition) }
        function onReleased(scenePosition) { rightClick.released(scenePosition) }
    }
    property TextMenu _textMenu: null   // made for the first field that's right-clicked
    readonly property Component _newTextMenu: Component {
        TextMenu { objectName: "textMenu" }
    }
    function _openTextMenu(editor: Item, at: point) {
        if (_textMenu)
            _textMenu.editor = editor
        else
            _textMenu = _newTextMenu.createObject(rightClick, { editor: editor }) as TextMenu
        _textMenu.aimAt(at)
        _show(_textMenu, "textField", editor, at.x, at.y)
    }
    readonly property MenuMark _textMark: MenuMark {
        parent: rightClick.key === "textField" ? rightClick._textMenu.editor : null
        anchors.fill: parent
    }
}
